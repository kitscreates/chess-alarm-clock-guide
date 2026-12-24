#include "sound.h"
#include <driver/i2s.h>
#if __has_include("alarm_sound.h")
#include "alarm_sound.h"   // made by tools/build_alarm.py; without it the built-in melody plays
#define RECORDED 1
#endif
#if __has_include("chess_sounds.h")
#include "chess_sounds.h"  // made by tools/build_sounds.py; without it simple beeps play
#define CHESS_SOUNDS 1
#endif

// I2S amplifier pins are printed next to the SPK connector.
static const int RATE = 22050;
static volatile bool ringing, muted;
static volatile int volume = 6, sfx = SFX_NONE, sfxThen = SFX_NONE;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t epoch;   // bumped to cut off whatever is playing

struct Note { float hz; int ms; };
static const Note RING[] = {{523,170},{659,170},{784,170},{1047,340},{784,170},{1047,510},{0,500},
                            {587,170},{698,170},{880,170},{1175,340},{880,170},{1175,510},{0,800}};
static const Note MOVE[] = {{330,45},{0,20}}, BAD[] = {{220,120},{175,200},{0,20}}, WIN[] = {{523,110},{659,110},{784,110},{1047,420},{0,60}};
static const Note* const SETS[] = {MOVE, MOVE, MOVE, MOVE, MOVE, MOVE, MOVE, BAD, WIN, RING};   // in Sfx order
static const int LENS[] = {2, 2, 2, 2, 2, 2, 2, 3, 5, 6};

static void note(const Note& n, float gain, uint32_t mine) {
  static int16_t buf[256 * 2]; size_t wr;
  int total = RATE * n.ms / 1000; float ph = 0, env = 1, dec = expf(-5.f / total);
  for (int done = 0; done < total && mine == epoch;) {
    int k = min(256, total - done);
    for (int i = 0; i < k; i++) {
      float s = 0;
      if (n.hz) {
        ph += n.hz / RATE; if (ph >= 1) ph -= 1;
        float attack = min(1.f, (done + i) / 80.f);
        s = (sinf(TWO_PI * ph) * .75f + sinf(2 * TWO_PI * ph) * .25f) * env * attack; env *= dec;
      }
      buf[2 * i] = buf[2 * i + 1] = (int16_t)(s * gain * 30000);
    }
    i2s_write(I2S_NUM_0, buf, k * 4, &wr, portMAX_DELAY);
    done += k;
  }
}
// Plays `len` samples of a recording from `pos`, looping, with silence past `size` if it doesn't loop; returns where it got to.
static int recording(const int16_t* pcm, int size, int pos, int len, float gain, uint32_t mine, bool in, bool out, bool loop) {
  static int16_t buf[256 * 2]; size_t wr;
  for (int done = 0; done < len && mine == epoch;) {
    int k = min(256, len - done);
    for (int i = 0; i < k; i++) {
      float edge = min(1.f, min(in ? done + i : 200, out ? len - done - i : 200) / 200.f);   // no click at the start or end
      buf[2 * i] = buf[2 * i + 1] = pos < size ? pcm[pos] * gain * edge : 0;
      if (++pos >= size && loop) pos = 0;
    }
    i2s_write(I2S_NUM_0, buf, k * 4, &wr, portMAX_DELAY);
    done += k;
  }
  return pos;
}
static char recent[25];       // last few effects played, for testing over USB
const char* soundLog() { return recent; }
static volatile int played;   // how far into the alarm we are, for testing over USB
int soundPos() { return played; }
static float level() { return muted ? 0 : .04f * powf(24.f, (constrain(volume, 1, 10) - 1) / 9.f); }  // even steps to the ear

static void effect(int s, uint32_t e) {
  int n = strlen(recent); if (n > 23) { memmove(recent, recent + 1, n); n--; } recent[n] = "mrxckps!wt"[s]; recent[n + 1] = 0;
#ifdef CHESS_SOUNDS
  if (s <= SFX_START) { recording(CLIPS[s], CLIP_LEN[s], 0, max(CLIP_LEN[s], RATE * 3 / 10), level(), e, false, false, false); return; }
#endif
#ifdef RECORDED
  if (s == SFX_TEST) { recording(ALARM_PCM, ALARM_LEN, 0, min(RATE * 5 / 2, ALARM_LEN), level(), e, true, true, true); return; }
#endif
  for (int i = 0; i < LENS[s] && e == epoch; i++) note(SETS[s][i], level() * (s == SFX_TEST ? 1 : .7f), e);
}

static void task(void*) {
  unsigned step = 0; bool was = false;
  for (;;) {
    portENTER_CRITICAL(&lock); int s = sfx, then = sfxThen; uint32_t e = epoch; sfx = sfxThen = SFX_NONE; portEXIT_CRITICAL(&lock);
    if (s != SFX_NONE) { effect(s, e); if (then != SFX_NONE && e == epoch) effect(then, e); }
    else if (ringing) {
      bool first = !was; if (first) { was = true; step = 0; }
#ifdef RECORDED
      step = played = recording(ALARM_PCM, ALARM_LEN, step, 1024, level(), e, first, false, true);
#else
      note(RING[step++ % (sizeof RING / sizeof *RING)], level(), e); played = step;
#endif
    } else { was = false; vTaskDelay(pdMS_TO_TICKS(10)); }
  }
}

void soundBegin() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX); c.sample_rate = RATE;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT; c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S; c.dma_buf_count = 4; c.dma_buf_len = 256; c.tx_desc_auto_clear = true;
  i2s_driver_install(I2S_NUM_0, &c, 0, NULL);
  i2s_pin_config_t p = {}; p.mck_io_num = p.data_in_num = I2S_PIN_NO_CHANGE;
  p.bck_io_num = 42; p.ws_io_num = 18; p.data_out_num = 17;
  i2s_set_pin(I2S_NUM_0, &p); i2s_zero_dma_buffer(I2S_NUM_0);
  xTaskCreatePinnedToCore(task, "sound", 4096, NULL, 3, NULL, 0);
}
void soundVolume(int v) { volume = v; }
static void queue(int s, int then) { portENTER_CRITICAL(&lock); sfx = s; sfxThen = then; epoch++; portEXIT_CRITICAL(&lock); }
void soundRing(bool on) {
  if (ringing == on) return;
  ringing = on; queue(SFX_NONE, SFX_NONE);   // cuts off anything still playing
}
void soundMute(bool on) { muted = on; }
void soundPlay(Sfx s, Sfx then) { queue(s, then); }
