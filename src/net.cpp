#include "net.h"
#include "config.h"
#include <WiFiManager.h>
#include <esp_sntp.h>

const Zone ZONES[] = {
  {"Pacific", "America/Los_Angeles,America/Vancouver,America/Tijuana", "PST8PDT,M3.2.0,M11.1.0"},
  {"Mountain", "America/Denver,America/Edmonton,America/Boise", "MST7MDT,M3.2.0,M11.1.0"},
  {"Arizona", "America/Phoenix", "MST7"},
  {"Central", "America/Chicago,America/Winnipeg", "CST6CDT,M3.2.0,M11.1.0"},
  {"Eastern", "America/New_York,America/Toronto,America/Detroit,America/Montreal", "EST5EDT,M3.2.0,M11.1.0"},
  {"Atlantic", "America/Halifax", "AST4ADT,M3.2.0,M11.1.0"},
  {"Newfoundland", "America/St_Johns", "NST3:30NDT,M3.2.0,M11.1.0"},
  {"Alaska", "America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
  {"Hawaii", "Pacific/Honolulu", "HST10"},
  {"Brazil", "America/Sao_Paulo", "<-03>3"},
  {"London", "Europe/London,Europe/Dublin,Europe/Lisbon", "GMT0BST,M3.5.0/1,M10.5.0"},
  {"Paris", "Europe/Paris,Europe/Berlin,Europe/Madrid,Europe/Rome,Europe/Amsterdam,Europe/Stockholm,Europe/Zurich", "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"Athens", "Europe/Athens,Europe/Helsinki,Europe/Kiev", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
  {"Dubai", "Asia/Dubai", "<+04>-4"},
  {"India", "Asia/Kolkata,Asia/Calcutta", "IST-5:30"},
  {"Bangkok", "Asia/Bangkok,Asia/Ho_Chi_Minh,Asia/Saigon,Asia/Jakarta", "<+07>-7"},
  {"China", "Asia/Shanghai,Asia/Hong_Kong,Asia/Taipei,Asia/Singapore,Asia/Manila,Australia/Perth", "CST-8"},
  {"Japan", "Asia/Tokyo,Asia/Seoul", "JST-9"},
  {"Sydney", "Australia/Sydney,Australia/Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
  {"New Zealand", "Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
};
const int ZONE_COUNT = sizeof ZONES / sizeof *ZONES;
volatile int zoneFromPhone = -1, wifiSaved = -1;
static volatile int why = 0; static volatile bool wantPortal; static volatile int zone;

static void syncClock() { configTzTime(ZONES[zone].posix, "pool.ntp.org", "time.google.com", "time.nist.gov"); }

static void task(void*) {
  static WiFiManager wm; static String html;
  html = "<label>Time zone</label><br><select name='tz' id='tz' style='width:100%;font-size:1em;padding:8px;margin:5px 0 15px'>";
  for (int i = 0; i < ZONE_COUNT; i++)
    html += "<option value='" + String(i) + "' data-n='," + ZONES[i].iana + ",'" + (i == zone ? " selected" : "") + ">" + ZONES[i].label + "</option>";
  html += "</select><script>(function(){var s=document.getElementById('tz'),n=','+Intl.DateTimeFormat().resolvedOptions().timeZone+',';for(var i=0;i<s.length;i++)if(s[i].dataset.n.indexOf(n)>=0)s.selectedIndex=i})()</script>";
  static WiFiManagerParameter tz(html.c_str());
  wm.setDebugOutput(false); wm.setConfigPortalBlocking(false); wm.setConnectTimeout(15);
  wm.setTitle(WIFI_NAME); wm.addParameter(&tz);
  std::vector<const char*> menu = {"wifi"}; wm.setMenu(menu);
  wm.setSaveParamsCallback([] {
    if (wm.server && wm.server->hasArg("tz")) { int z = wm.server->arg("tz").toInt(); if (z >= 0 && z < ZONE_COUNT) zoneFromPhone = z; }
  });
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t i) {
    int r = i.wifi_sta_disconnected.reason;
    if (r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_FAIL) why = 1;
    else if (r == WIFI_REASON_NO_AP_FOUND) why = 2;
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  bool portal = false, up = false; uint32_t tried = 0;
  wifiSaved = wm.getWiFiIsSaved();
  if (wifiSaved) { WiFi.begin(); tried = millis(); }
  for (;;) {
    if (wantPortal && !portal) { WiFi.disconnect(); wm.startConfigPortal(WIFI_NAME); portal = true; }
    if (portal) {
      wm.process();
      if (!wantPortal || !wm.getConfigPortalActive()) {
        if (wm.getConfigPortalActive()) wm.stopConfigPortal();
        portal = false; wantPortal = false; tried = millis();
        if (WiFi.status() != WL_CONNECTED && wm.getWiFiIsSaved()) { WiFi.mode(WIFI_STA); WiFi.begin(); }
      }
    } else if (WiFi.status() != WL_CONNECTED && millis() - tried > (why == 1 ? 300000 : 30000)) {
      tried = millis(); if (wm.getWiFiIsSaved()) WiFi.reconnect();  // unlike begin(), this doesn't rewrite settings in flash
    }
    bool now = WiFi.status() == WL_CONNECTED;
    if (now && !up) { why = 0; syncClock(); }
    up = now;
    vTaskDelay(pdMS_TO_TICKS(portal ? 5 : 200));
  }
}
void netBegin(int z) { zone = z; setenv("TZ", ZONES[z].posix, 1); tzset(); xTaskCreatePinnedToCore(task, "net", 10240, NULL, 1, NULL, 0); }
void netZone(int z) { zone = z; setenv("TZ", ZONES[z].posix, 1); tzset(); }
void netPortal(bool on) { wantPortal = on; }
bool netConnected() { return WiFi.status() == WL_CONNECTED; }
const char* netProblem() { return netConnected() || !why ? nullptr : why == 1 ? "WiFi password didn't work" : "Can't find your WiFi"; }
String netName() { return WiFi.SSID(); }
