#include "AWiFi.h"

#define WIFI_CONNECT_TIMEOUT 20               // seconds, one connection attempt made by WiFiManager
#define WIFI_PORTAL_TIMEOUT 180               // seconds, portal lifetime when credentials are already saved
#define WIFI_RETRY_INTERVAL (20 * 1000UL)     // ms between station connection attempts
#define WIFI_PORTAL_REOPEN (15 * 60 * 1000UL) // ms offline with saved credentials before the portal opens again

WiFiManager wm;

String mac, deviceId, ip;
uint32_t wifiSession = 0;

static volatile bool stationGotIp = false; //set by the Wi-Fi event task, consumed by handleWiFi()
static bool stationUp = false;
static uint32_t stationDownSince = 0;
static uint32_t lastAttempt = 0;

//The MAC is in eFuse, so identity does not depend on a connection
void initDeviceId() {
  mac = WiFi.macAddress();
  deviceId = mac;//use ESP unique MAC as device id
  deviceId.replace(":", "-");
  Serial.printf("Device MAC = %s\n", mac.c_str());
}

bool wifiReady() {
  return !wm.getConfigPortalActive() && WiFi.status() == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0;
}

//Without credentials the portal is the only way forward, so it never times out.
//With credentials it closes and the station gets another chance.
static void setPortalTimeout(bool saved) {
  wm.setConfigPortalTimeout(saved ? WIFI_PORTAL_TIMEOUT : 0);
}

static void logPortal(bool saved) {
  if (wm.getConfigPortalActive())
    Serial.printf("[%lu] WiFi: portal open at %s, saved credentials: %s\n", millis(), WiFi.softAPIP().toString().c_str(), saved ? "yes" : "no");
  else
    Serial.printf("[%lu] WiFi: portal did not start\n", millis());
}

void initWiFi() {
  Serial.printf("[%lu] WiFi: init\n", millis());

  WiFi.onEvent(onWifiConnect, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  WiFi.mode(WIFI_STA);

  bool saved = wm.getWiFiIsSaved();
  wm.setConfigPortalBlocking(false); // Enable non-blocking mode
  wm.setConnectTimeout(WIFI_CONNECT_TIMEOUT);
  setPortalTimeout(saved);

  bool connected = wm.autoConnect(wm.getDefaultAPName().c_str(), WM_PASSWORD); // password protected ap

  //From here handleWiFi() is the only one who reconnects the station
  WiFi.setAutoReconnect(false);
  stationDownSince = lastAttempt = millis();
  if (!connected) logPortal(saved);
}

void handleWiFi() {
  if (wm.getConfigPortalActive()) {
    wm.process();
    if (wm.getConfigPortalActive()) return; //the station is not touched while the portal is open
    Serial.printf("[%lu] WiFi: portal closed\n", millis());
    stationDownSince = millis();
    lastAttempt = millis() - WIFI_RETRY_INTERVAL;
  }

  if (stationGotIp) {
    stationGotIp = false;
    stationUp = true;
    wifiSession++;
    ip = "";//Make IP empty to force IP storing into Firebase
    Serial.printf("[%lu] WiFi: connected, IP %s\n", millis(), WiFi.localIP().toString().c_str());
  }
  if (wifiReady()) return;

  if (stationUp) {
    stationUp = false;
    stationDownSince = millis();
    lastAttempt = millis() - WIFI_RETRY_INTERVAL;
    Serial.printf("[%lu] WiFi: connection lost\n", millis());
  }

  if (millis() - lastAttempt < WIFI_RETRY_INTERVAL) return;
  lastAttempt = millis();

  bool saved = wm.getWiFiIsSaved();
  if (!saved || millis() - stationDownSince >= WIFI_PORTAL_REOPEN) {
    setPortalTimeout(saved);
    wm.startConfigPortal(wm.getDefaultAPName().c_str(), WM_PASSWORD);
    logPortal(saved);
    return;
  }

  Serial.printf("[%lu] WiFi: reconnecting\n", millis());
  WiFi.disconnect();
  WiFi.begin(); //uses the credentials saved by the portal
}

//Runs in the Wi-Fi event task: only raise a flag here
void onWifiConnect(WiFiEvent_t event, WiFiEventInfo_t info) {
  stationGotIp = true;
}
