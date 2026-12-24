// RGB panel driver for the CrowPanel 5" (pins and timings from Elecrow's V3.0 example).
//
// Register setup follows LovyanGFX's Bus_RGB (FreeBSD licence, github.com/lovyan03/LovyanGFX), with two changes:
//  1. Pixels are clocked on the edge this panel needs (pclk_active_neg), which Bus_RGB ignores.
//  2. The panel is fed from a ring of small buffers in internal RAM instead of straight from PSRAM, so drawing and
//     WiFi can't starve it. An interrupt refills each buffer from the framebuffer as soon as it has been sent.
//     Many small buffers ride out longer delays than two big ones: 11 of 12 are always waiting, about 3.9 ms.
#include "panel.h"
#include <driver/gpio.h>
#include <esp_intr_alloc.h>
#include <esp_lcd_panel_io.h>
#include <esp_rom_gpio.h>
#include <hal/dma_types.h>
#include <hal/gpio_hal.h>
#include <hal/gdma_ll.h>
#include <hal/lcd_ll.h>
#include <soc/gdma_channel.h>
#include <soc/gdma_struct.h>
#include <soc/lcd_cam_struct.h>
#include <soc/lcd_periph.h>
#include <soc/periph_defs.h>

static const int W = 800, H = 480, LINES = 5, CHUNKS = H / LINES, BUFS = 12;  // CHUNKS must be a multiple of BUFS
static const int CHUNK_BYTES = W * LINES * 2, PART = 4000, PARTS = CHUNK_BYTES / PART;
static const int HFP = 8, HSW = 4, HBP = 43, VFP = 8, VSW = 4, VBP = 12;

static uint8_t *frame, *bounce[BUFS];
static dma_descriptor_t* desc;
static int ch = -1;
static volatile int next_;           // chunk to load at the next refill
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
PanelStats panelStats;

// The buffer that was sent last.
static inline int sent() { return ((dma_descriptor_t*)GDMA.channel[ch].out.eof_des_addr - desc) / PARTS; }

static void refillIsr(void*) {
  // Chunk n always goes through buffer n % BUFS. Refill every buffer sent so far: several after a delay, or none if
  // the last run already did it.
  GDMA.channel[ch].out.int_clr.val = 1 << 1;                             // out_eof
  for (uint32_t n; (n = (sent() + 1 - next_ % BUFS + BUFS) % BUFS);) {
    if (n > panelStats.maxBehind) panelStats.maxBehind = n;
    uint32_t t = micros(); int b = next_ % BUFS;
    memcpy(bounce[b], frame + next_ * CHUNK_BYTES, CHUNK_BYTES);
    next_ = (next_ + 1) % CHUNKS;
    t = micros() - t; if (t > panelStats.maxCopyUs) panelStats.maxCopyUs = t;
    if ((sent() + 1) % BUFS == b) panelStats.late++;                     // the panel got here first: this shows as a flicker
  }
}

static void vsyncIsr(void*) {
  uint32_t st = LCD_CAM.lc_dma_int_st.val & 3; LCD_CAM.lc_dma_int_clr.val = st;
  if (!(st & LCD_LL_EVENT_VSYNC_END)) return;
  panelStats.frames++;
  // A new frame starts with the first BUFS chunks loaded, or a few less if refills are running behind. Anything else
  // means they were held up for long (saving settings does that): realign, keeping to the same buffer.
  portENTER_CRITICAL_ISR(&lock);
  if (next_ < 1 || next_ > BUFS) { next_ = next_ % BUFS ? next_ % BUFS : BUFS; panelStats.resync++; }
  portEXIT_CRITICAL_ISR(&lock);
}

static void route(int pin, int sig) {
  gpio_hal_iomux_func_sel(GPIO_PIN_MUX_REG[pin], PIN_FUNC_GPIO);
  gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(pin, sig, false, false);
}

static void setClock(int divider, int edge) {
  typeof(LCD_CAM.lcd_clock) c; c.val = 0;
  c.lcd_clk_sel = 2; c.lcd_clkm_div_num = 4; c.lcd_clkm_div_a = 1; c.lcd_clkm_div_b = 0;  // 240 MHz / 4
  c.lcd_clkcnt_n = divider - 1; c.lcd_ck_out_edge = edge; c.lcd_ck_idle_edge = 0; c.clk_en = 1;
  LCD_CAM.lcd_clock.val = c.val;
}
void panelTune(int divider, int edge) { setClock(constrain(divider, 2, 20), edge); LCD_CAM.lcd_user.lcd_update = 1; }

#define FAIL(n) { Serial.printf("PANEL failed at step %d\n", n); return false; }
static bool start() {
  static const int8_t DATA[16] = {8,3,46,9,1, 5,6,7,15,16,4, 45,48,47,21,14};  // B0-4, G0-5, R0-4
  // Let ESP-IDF power up the peripheral and reserve a DMA channel, then set it up by hand.
  esp_lcd_i80_bus_config_t bc = {}; esp_lcd_i80_bus_handle_t bus;
  bc.dc_gpio_num = 41; bc.wr_gpio_num = 0; bc.clk_src = LCD_CLK_SRC_PLL160M; bc.bus_width = 16; bc.max_transfer_bytes = 4092;
  for (int i = 0; i < 16; i++) bc.data_gpio_nums[i] = DATA[i];
  if (esp_lcd_new_i80_bus(&bc, &bus) != ESP_OK) FAIL(1)
  auto& sg = lcd_periph_signals.panels[0];
  for (int i = 0; i < 16; i++) route(DATA[i], sg.data_sigs[i]);
  route(40, sg.de_sig); route(39, sg.hsync_sig); route(41, sg.vsync_sig); route(0, sg.pclk_sig);
  for (int i = 0; i < SOC_GDMA_PAIRS_PER_GROUP; i++) if (GDMA.channel[i].out.peri_sel.sel == SOC_GDMA_TRIG_PERIPH_LCD0) ch = i;
  if (ch < 0) FAIL(2)

  // One endless loop of descriptors over all the buffers, with an "end" marker after each buffer.
  for (int i = 0; i < PARTS * BUFS; i++) {
    desc[i].dw0.size = desc[i].dw0.length = PART; desc[i].dw0.suc_eof = i % PARTS == PARTS - 1; desc[i].dw0.owner = 1;
    desc[i].buffer = bounce[i / PARTS] + i % PARTS * PART; desc[i].next = &desc[(i + 1) % (PARTS * BUFS)];
  }
  for (int i = 0; i < BUFS; i++) memcpy(bounce[i], frame + i * CHUNK_BYTES, CHUNK_BYTES);
  next_ = BUFS;

  auto& L = LCD_CAM;
  L.lcd_user.lcd_start = 0; L.lcd_user.lcd_update = 1; L.lc_dma_int_ena.val = 0;
  setClock(5, 1);
  typeof(L.lcd_user) u; u.val = 0; u.lcd_always_out_en = 1; u.lcd_2byte_en = 1; u.lcd_dout = 1; u.lcd_update = 1; u.lcd_reset = 1; u.lcd_dummy_cyclelen = 3; L.lcd_user.val = u.val;
  typeof(L.lcd_misc) m; m.val = 0; m.lcd_afifo_reset = 1; m.lcd_next_frame_en = 1; m.lcd_bk_en = 1; L.lcd_misc.val = m.val;
  typeof(L.lcd_ctrl) c0; c0.val = 0; c0.lcd_hb_front = HBP + HSW - 1; c0.lcd_va_height = H - 1; c0.lcd_vt_height = VSW + VBP + H + VFP - 1; c0.lcd_rgb_mode_en = 1; L.lcd_ctrl.val = c0.val;
  typeof(L.lcd_ctrl1) c1; c1.val = 0; c1.lcd_vb_front = VBP + VSW - 1; c1.lcd_ha_width = W - 1; c1.lcd_ht_width = HSW + HBP + W + HFP - 1; L.lcd_ctrl1.val = c1.val;
  typeof(L.lcd_ctrl2) c2; c2.val = 0; c2.lcd_vsync_width = VSW - 1; c2.lcd_hsync_width = HSW - 1; c2.lcd_hs_blank_en = 1; L.lcd_ctrl2.val = c2.val;
  L.lcd_user.lcd_update = 1;

  auto& D = GDMA.channel[ch].out;
  D.conf0.out_rst = 1; D.conf0.out_rst = 0;
  typeof(D.conf0) d0; d0.val = 0; d0.out_eof_mode = 1; d0.outdscr_burst_en = 1; d0.out_data_burst_en = 1; D.conf0.val = d0.val;
  D.int_ena.val = 0; D.int_clr.val = ~0u;
  intr_handle_t h;
  if (esp_intr_alloc(ETS_DMA_OUT_CH0_INTR_SOURCE + ch, ESP_INTR_FLAG_LEVEL3, refillIsr, nullptr, &h) != ESP_OK) FAIL(3)
  if (esp_intr_alloc(ETS_LCD_CAM_INTR_SOURCE, ESP_INTR_FLAG_LEVEL1 | ESP_INTR_FLAG_SHARED, vsyncIsr, nullptr, &h) != ESP_OK) FAIL(4)  // shares the bus driver's level
  D.int_ena.val = 1 << 1; L.lc_dma_int_clr.val = 3; L.lc_dma_int_ena.val = LCD_LL_EVENT_VSYNC_END;
  D.link.addr = (uint32_t)desc & 0xFFFFF; D.link.start = 1;
  delayMicroseconds(5);
  L.lcd_user.lcd_update = 1; L.lcd_user.lcd_start = 1;
  return true;
}

uint16_t* panelBegin() {
  frame = (uint8_t*)heap_caps_aligned_alloc(64, W * H * 2, MALLOC_CAP_SPIRAM);
  for (auto& b : bounce) b = (uint8_t*)heap_caps_aligned_alloc(16, CHUNK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  desc = (dma_descriptor_t*)heap_caps_aligned_alloc(16, sizeof(dma_descriptor_t) * PARTS * BUFS, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  for (auto b : bounce) if (!b) return nullptr;
  if (!frame || !desc) return nullptr;
  memset(frame, 0, W * H * 2);
  // Interrupts run on the core that sets them up: use core 1, away from WiFi. They pause drawing
  // while they copy, so the copy gets PSRAM to itself.
  static volatile int ok = -1;
  xTaskCreatePinnedToCore([](void*) { ok = start(); vTaskDelete(nullptr); }, "panel", 4096, nullptr, 20, nullptr, 1);
  while (ok < 0) delay(1);
  return ok ? (uint16_t*)frame : nullptr;
}
