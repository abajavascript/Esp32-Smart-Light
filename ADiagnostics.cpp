#include "ADiagnostics.h"
#include <json/FirebaseJson.h>

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#define DIAG_HAS_WIFI 1
#elif defined(ESP32)
#include <esp_ota_ops.h>
#include <esp_timer.h>
// These chips have no Wi-Fi radio of their own.
#if defined(CONFIG_IDF_TARGET_ESP32H2) || defined(CONFIG_IDF_TARGET_ESP32P4)
#define DIAG_HAS_WIFI 0
#else
#include <WiFi.h>
#define DIAG_HAS_WIFI 1
#endif
#else
#error "ADiagnostics supports ESP32 family and ESP8266 only"
#endif

static void addText(FirebaseJson &json, const char *key, const char *value) {
  if (value && value[0]) json.add(key, String(value));
}

// For values where 0 means "not available".
static void addNonZero(FirebaseJson &json, const char *key, uint32_t value) {
  if (value) json.add(key, value);
}

static uint32_t sketchSizeCached() {
  // On ESP32 this hashes the whole image. It cannot change while the sketch runs.
  static uint32_t size = 0;
  if (!size) size = ESP.getSketchSize();
  return size;
}

static void collectDevice(FirebaseJson &json) {
#if defined(ESP32)
  addText(json, "chipModel", ESP.getChipModel());
  json.add("chipRevision", (uint32_t)ESP.getChipRevision());
  json.add("chipCores", (uint32_t)ESP.getChipCores());
  addNonZero(json, "cpuFreqMHz", ESP.getCpuFreqMHz());
  addNonZero(json, "apbFreqHz", getApbFrequency());
  addText(json, "sdkVersion", ESP.getSdkVersion());
#if defined(ESP_ARDUINO_VERSION_MAJOR)
  char core[16];
  snprintf(core, sizeof(core), "%d.%d.%d", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  addText(json, "arduinoCoreVersion", core);
#endif
#else
  addText(json, "chipModel", "ESP8266");
  json.add("chipCores", (uint32_t)1);
  addNonZero(json, "cpuFreqMHz", ESP.getCpuFreqMHz());
  addText(json, "sdkVersion", ESP.getSdkVersion());
  addText(json, "arduinoCoreVersion", ESP.getCoreVersion().c_str());
#endif
}

static void collectFlash(FirebaseJson &json) {
#if defined(ESP32)
  addNonZero(json, "flashChipSize", ESP.getFlashChipSize());
#else
  // getFlashChipSize() is the size chosen at build time here.
  addNonZero(json, "flashChipSize", ESP.getFlashChipRealSize());
#endif
  addNonZero(json, "flashChipSpeedHz", ESP.getFlashChipSpeed());
  addNonZero(json, "sketchSize", sketchSizeCached());
  json.add("freeSketchSpace", (uint32_t)ESP.getFreeSketchSpace());
#if defined(ESP32)
  const esp_partition_t *ota = esp_ota_get_next_update_partition(NULL);
  if (ota) json.add("otaPartitionSize", (uint32_t)ota->size);
#endif
}

static void collectMemory(FirebaseJson &json) {
  json.add("freeHeap", (uint32_t)ESP.getFreeHeap());
#if defined(ESP32)
  json.add("heapSize", (uint32_t)ESP.getHeapSize());
  json.add("minFreeHeap", (uint32_t)ESP.getMinFreeHeap());
  json.add("maxAllocHeap", (uint32_t)ESP.getMaxAllocHeap());
  uint32_t psram = ESP.getPsramSize();
  if (psram) {
    json.add("psramSize", psram);
    json.add("freePsram", (uint32_t)ESP.getFreePsram());
  }
#else
  json.add("maxAllocHeap", (uint32_t)ESP.getMaxFreeBlockSize());
#endif
}

static void collectRuntime(FirebaseJson &json) {
  // 64-bit counters, so uptime does not wrap after 49 days as millis() does.
#if defined(ESP32)
  json.add("uptimeSeconds", (uint32_t)(esp_timer_get_time() / 1000000LL));
#else
  json.add("uptimeSeconds", (uint32_t)(micros64() / 1000000ULL));
#endif
#if DIAG_HAS_WIFI
  if (WiFi.status() == WL_CONNECTED) {
    int rssi = WiFi.RSSI();
    if (rssi < 0) json.add("rssi", rssi);
  }
#endif
}

void diagnosticsCollect(FirebaseJson &json, const ADiagnosticsApp &app) {
  // Heap first: the JSON being built takes heap itself.
  collectMemory(json);

  addText(json, "deviceType", app.deviceType);
  addText(json, "firmwareVersion", app.firmwareVersion);
  collectDevice(json);
  collectFlash(json);
  if (app.filesystemTotalBytes) {
    json.add("filesystemTotalBytes", app.filesystemTotalBytes);
    json.add("filesystemUsedBytes", app.filesystemUsedBytes);
  }
  collectRuntime(json);
}
