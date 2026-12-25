#include "AEventLog.h"

#include "AButton.h"
#include "ARelay.h"
#include <TimeLib.h>
#include "ANTPTime.h"

#include <FirebaseESP32.h>
#include <Preferences.h>
#include <esp_system.h>
#include <stdio.h>
#include <string.h>

extern FirebaseData fbdo;
extern String deviceId;
extern ARelayArr relays;
bool fbReady();  // AFirebase.h

static const uint8_t EVENT_RAM = 32;
static const uint8_t EVENT_NVS = 8;
static const uint8_t EVENT_NOTE_LEN = 32;
static const uint8_t EVENT_VERSION = 1;

static const uint8_t EVT_BOOT = 1;
static const uint8_t EVT_BUTTON = 2;
static const uint8_t EVT_SCHEDULE = 3;
static const uint8_t EVT_SET = 4;
static const uint8_t EVT_CONFIG = 5;

static const uint8_t EVT_HAS_TIME = 0x01;
static const uint8_t EVT_PENDING_UPLOAD = 0x02;

struct RelayEvent {
  uint32_t stamp;
  uint16_t beforeMask;
  uint16_t afterMask;
  uint16_t msPart;
  uint16_t seq;
  uint8_t src;
  uint8_t detail;
  uint8_t click;
  uint8_t flags;
  uint8_t width;
  uint8_t pad[3];
  char note[EVENT_NOTE_LEN];
};

struct EventNvsBlob {
  uint8_t version;
  uint8_t count;
  uint8_t pad[2];
  RelayEvent items[EVENT_NVS];
};

static volatile RelayEvent ramLog[EVENT_RAM];
static volatile uint8_t ramHead = 0;
static volatile uint8_t ramCount = 0;
static volatile uint16_t nextSeq = 1;
static volatile uint32_t timeEpoch = 0;
static volatile uint32_t timeMillis = 0;
static volatile uint32_t nvsGen = 0;
static volatile bool nvsDirty = false;
static portMUX_TYPE eventMux = portMUX_INITIALIZER_UNLOCKED;

static const char *srcName(uint8_t src) {
  switch (src) {
    case EVT_BOOT: return "boot";
    case EVT_BUTTON: return "button";
    case EVT_SCHEDULE: return "schedule";
    case EVT_SET: return "set";
    case EVT_CONFIG: return "config";
    default: return "";
  }
}

static const char *clickName(uint8_t click) {
  switch (click) {
    case SHORT_CLICK: return "short";
    case LONG_CLICK: return "long";
    case LONGLONG_CLICK: return "verylong";
    default: return "";
  }
}

static const char *resetReasonName(uint8_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_EXT: return "EXT";
    case ESP_RST_SW: return "SW";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INT_WDT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    default: return "UNKNOWN";
  }
}

static void copyOut(const volatile RelayEvent *src, RelayEvent *dst) {
  dst->stamp = src->stamp;
  dst->beforeMask = src->beforeMask;
  dst->afterMask = src->afterMask;
  dst->msPart = src->msPart;
  dst->seq = src->seq;
  dst->src = src->src;
  dst->detail = src->detail;
  dst->click = src->click;
  dst->flags = src->flags;
  dst->width = src->width;
  for (uint8_t i = 0; i < EVENT_NOTE_LEN; i++) dst->note[i] = src->note[i];
  dst->note[EVENT_NOTE_LEN - 1] = 0;
}

static void refreshTimeCache(bool force) {
  static uint32_t lastRefresh = 0;
  uint32_t ms = millis();
  // ISR stamps from this cache. Until NTP exists, keep probing; after that, once a second is enough.
  uint32_t waitMs = timeEpoch ? 1000 : 200;
  if (!force && (uint32_t)(ms - lastRefresh) < waitMs) return;
  lastRefresh = ms;
  time_t now = getCachedNow();
  if (!now) return;
  portENTER_CRITICAL(&eventMux);
  timeEpoch = (uint32_t)now;
  timeMillis = millis();
  portEXIT_CRITICAL(&eventMux);
}

static void IRAM_ATTR commitEvent(RelayEvent ev, bool fromIsr) {
  uint32_t ms = millis();
  if (fromIsr) portENTER_CRITICAL_ISR(&eventMux);
  else portENTER_CRITICAL(&eventMux);

  ev.msPart = (uint16_t)(ms % 1000);
  if (timeEpoch) {
    // millis() was sampled before the lock; if the cache is newer, keep this second.
    uint32_t delta = ms - timeMillis;
    ev.stamp = timeEpoch;
    if ((int32_t)delta > 0) ev.stamp += delta / 1000;
    ev.flags = (uint8_t)(EVT_HAS_TIME | EVT_PENDING_UPLOAD);
  } else {
    ev.stamp = ms;
    ev.flags = EVT_PENDING_UPLOAD;
  }
  ev.seq = nextSeq++;
  if (ev.width > 16) ev.width = 16;

  volatile RelayEvent *dst = &ramLog[ramHead];
  dst->stamp = ev.stamp;
  dst->beforeMask = ev.beforeMask;
  dst->afterMask = ev.afterMask;
  dst->msPart = ev.msPart;
  dst->seq = ev.seq;
  dst->src = ev.src;
  dst->detail = ev.detail;
  dst->click = ev.click;
  dst->flags = ev.flags;
  dst->width = ev.width;
  for (uint8_t i = 0; i < EVENT_NOTE_LEN; i++) dst->note[i] = ev.note[i];

  ramHead = (uint8_t)((ramHead + 1) % EVENT_RAM);
  if (ramCount < EVENT_RAM) ramCount++;
  nvsGen++;
  nvsDirty = true;

  if (fromIsr) portEXIT_CRITICAL_ISR(&eventMux);
  else portEXIT_CRITICAL(&eventMux);
}

static RelayEvent makeEvent(uint8_t src, uint8_t detail, uint8_t click, uint16_t beforeMask, uint16_t afterMask, uint8_t width, const char *note) {
  RelayEvent ev;
  memset(&ev, 0, sizeof(ev));
  ev.src = src;
  ev.detail = detail;
  ev.click = click;
  ev.beforeMask = beforeMask;
  ev.afterMask = afterMask;
  ev.width = width;
  if (note) {
    // Keep the cut on a UTF-8 boundary so a Cyrillic schedule name stays valid JSON.
    uint8_t i = 0;
    while (note[i] && i < EVENT_NOTE_LEN - 1) {
      uint8_t need = 1;
      unsigned char lead = (unsigned char)note[i];
      if ((lead & 0x80) == 0x00) need = 1;
      else if ((lead & 0xE0) == 0xC0) need = 2;
      else if ((lead & 0xF0) == 0xE0) need = 3;
      else if ((lead & 0xF8) == 0xF0) need = 4;
      else break;
      if ((uint8_t)(i + need) >= EVENT_NOTE_LEN) break;
      bool whole = true;
      for (uint8_t k = 1; k < need; k++) {
        if (((unsigned char)note[i + k] & 0xC0) != 0x80) {
          whole = false;
          break;
        }
      }
      if (!whole) break;
      for (uint8_t k = 0; k < need; k++) ev.note[i + k] = note[i + k];
      i = (uint8_t)(i + need);
    }
  }
  return ev;
}

static void eventLogPersist();

static void pushFromLoop(uint8_t src, uint8_t detail, uint8_t click, uint16_t beforeMask, uint16_t afterMask, const char *note) {
  refreshTimeCache(true);
  int width = relays.getLength();
  if (width < 0) width = 0;
  if (width > 16) width = 16;
  commitEvent(makeEvent(src, detail, click, beforeMask, afterMask, (uint8_t)width, note), false);
  // ISR events are flushed from loop. These sources can sit on flash immediately.
  eventLogPersist();
}

static void fillBlob(EventNvsBlob *blob) {
  memset(blob, 0, sizeof(*blob));
  blob->version = EVENT_VERSION;
  uint8_t n = ramCount < EVENT_NVS ? ramCount : EVENT_NVS;
  blob->count = n;
  if (!n) return;
  uint8_t idx = (uint8_t)((ramHead + EVENT_RAM - n) % EVENT_RAM);
  for (uint8_t i = 0; i < n; i++) {
    copyOut(&ramLog[idx], &blob->items[i]);
    idx = (uint8_t)((idx + 1) % EVENT_RAM);
  }
}

static void eventLogPersist() {
  if (!nvsDirty) return;

  EventNvsBlob blob;
  uint32_t gen;
  portENTER_CRITICAL(&eventMux);
  gen = nvsGen;
  fillBlob(&blob);
  portEXIT_CRITICAL(&eventMux);

  Preferences prefs;
  if (!prefs.begin("evt-log", false)) return;
  size_t wrote = prefs.putBytes("log", &blob, sizeof(blob));
  prefs.end();
  if (wrote != sizeof(blob)) return;

  portENTER_CRITICAL(&eventMux);
  if (nvsGen == gen) nvsDirty = false;
  portEXIT_CRITICAL(&eventMux);
}

static void formatMask(uint16_t mask, uint8_t width, char *out) {
  if (width == 0 || width > 16) width = 16;
  for (uint8_t i = 0; i < width; i++) {
    uint8_t bit = (uint8_t)(width - 1 - i);
    out[i] = (mask & (1u << bit)) ? '1' : '0';
  }
  out[width] = 0;
}

static bool copyOldestPending(RelayEvent *out, uint8_t *slot) {
  bool found = false;
  portENTER_CRITICAL(&eventMux);
  if (ramCount) {
    uint8_t idx = (uint8_t)((ramHead + EVENT_RAM - ramCount) % EVENT_RAM);
    for (uint8_t n = 0; n < ramCount; n++) {
      if (ramLog[idx].flags & EVT_PENDING_UPLOAD) {
        copyOut(&ramLog[idx], out);
        *slot = idx;
        found = true;
        break;
      }
      idx = (uint8_t)((idx + 1) % EVENT_RAM);
    }
  }
  portEXIT_CRITICAL(&eventMux);
  return found;
}

static void markUploaded(uint8_t slot, uint16_t seq) {
  portENTER_CRITICAL(&eventMux);
  if (slot < EVENT_RAM && ramLog[slot].seq == seq) {
    ramLog[slot].flags = (uint8_t)(ramLog[slot].flags & ~EVT_PENDING_UPLOAD);
    nvsGen++;
    nvsDirty = true;
  }
  portEXIT_CRITICAL(&eventMux);
}

static void eventLogUploadOne() {
  static uint32_t notBefore = 0;
  if ((int32_t)(millis() - notBefore) < 0) return;
  if (!deviceId.length()) return;

  RelayEvent ev;
  uint8_t slot = 0;
  if (!copyOldestPending(&ev, &slot)) return;
  if (!fbReady()) return;

  char beforeStr[17];
  char afterStr[17];
  formatMask(ev.beforeMask, ev.width, beforeStr);
  formatMask(ev.afterMask, ev.width, afterStr);

  FirebaseJson json;
  json.set("src", String(srcName(ev.src)));
  json.set("before", String(beforeStr));
  json.set("after", String(afterStr));
  if (ev.src == EVT_BUTTON) {
    json.set("btn", (int)ev.detail);
    const char *click = clickName(ev.click);
    if (click[0]) json.set("click", String(click));
  } else if (ev.src == EVT_BOOT) {
    json.set("reset", String(ev.note));
    json.set("resetCode", (int)ev.detail);
  } else if (ev.note[0]) {
    json.set("note", String(ev.note));
  }

  String path = "/sensors/" + deviceId + "/events/";
  if (ev.flags & EVT_HAS_TIME) {
    time_t t = (time_t)ev.stamp;
    char clock[20];
    snprintf(clock, sizeof(clock), "%04u/%02u/%02u/%02u/%02u/%02u",
             (unsigned)year(t), (unsigned)month(t), (unsigned)day(t),
             (unsigned)hour(t), (unsigned)minute(t), (unsigned)second(t));
    json.set("t", String(clock));
    // Second in the path, plus ms and seq so two events in the same second both remain.
    char leaf[40];
    snprintf(leaf, sizeof(leaf), "%s/%03u-%u", clock, ev.msPart, ev.seq);
    path += leaf;
  } else {
    json.set("ms", String(ev.stamp));
    char leaf[32];
    snprintf(leaf, sizeof(leaf), "ms/%lu-%u", (unsigned long)ev.stamp, ev.seq);
    path += leaf;
  }

  bool ok = Firebase.set(fbdo, path.c_str(), json);
  Serial.printf("Store event %s to %s... %s\n", srcName(ev.src), path.c_str(), ok ? "ok" : fbdo.errorReason().c_str());
  if (!ok) {
    // Without internet each try blocks loop() until it times out, so keep them rare.
    notBefore = millis() + 30000;
    return;
  }
  markUploaded(slot, ev.seq);
}

void eventLogBegin() {
  EventNvsBlob blob;
  memset(&blob, 0, sizeof(blob));
  Preferences prefs;
  if (!prefs.begin("evt-log", true)) return;
  size_t n = prefs.getBytes("log", &blob, sizeof(blob));
  prefs.end();
  if (n != sizeof(blob) || blob.version != EVENT_VERSION || blob.count > EVENT_NVS) return;

  uint16_t maxSeq = 0;
  for (uint8_t i = 0; i < blob.count; i++) {
    ramLog[i].stamp = blob.items[i].stamp;
    ramLog[i].beforeMask = blob.items[i].beforeMask;
    ramLog[i].afterMask = blob.items[i].afterMask;
    ramLog[i].msPart = blob.items[i].msPart;
    ramLog[i].seq = blob.items[i].seq;
    ramLog[i].src = blob.items[i].src;
    ramLog[i].detail = blob.items[i].detail;
    ramLog[i].click = blob.items[i].click;
    ramLog[i].flags = blob.items[i].flags;
    ramLog[i].width = blob.items[i].width;
    for (uint8_t c = 0; c < EVENT_NOTE_LEN; c++) ramLog[i].note[c] = blob.items[i].note[c];
    if (blob.items[i].seq > maxSeq) maxSeq = blob.items[i].seq;
  }
  ramCount = blob.count;
  ramHead = blob.count;
  nextSeq = (uint16_t)(maxSeq + 1);
  if (!nextSeq) nextSeq = 1;
}

void eventLogBoot(uint16_t maskAfter) {
  // pushFromLoop writes NVS before returning, so this survives the Wi-Fi startup delay.
  uint8_t reason = (uint8_t)esp_reset_reason();
  pushFromLoop(EVT_BOOT, reason, 0, 0, maskAfter, resetReasonName(reason));
}

void eventLogConfig(uint16_t beforeMask, uint16_t afterMask, const char *note) {
  pushFromLoop(EVT_CONFIG, 0, 0, beforeMask, afterMask, note);
}

void eventLogPushSet(uint16_t beforeMask, uint16_t afterMask) {
  pushFromLoop(EVT_SET, 0, 0, beforeMask, afterMask, nullptr);
}

void eventLogPushSchedule(const char *description, uint16_t beforeMask, uint16_t afterMask) {
  pushFromLoop(EVT_SCHEDULE, 0, 0, beforeMask, afterMask, description);
}

void IRAM_ATTR eventLogPushButtonIsr(uint8_t buttonIndex, uint8_t click, uint16_t beforeMask, uint16_t afterMask, uint8_t width) {
  RelayEvent ev;
  uint8_t *raw = (uint8_t *)&ev;
  for (unsigned i = 0; i < sizeof(ev); i++) raw[i] = 0;
  ev.src = EVT_BUTTON;
  ev.detail = buttonIndex;
  ev.click = click;
  ev.beforeMask = beforeMask;
  ev.afterMask = afterMask;
  ev.width = width;
  commitEvent(ev, true);
}

void eventLogService() {
  refreshTimeCache(false);
  eventLogPersist();
  eventLogUploadOne();
}

const char *eventLogLatestSrc() {
  uint8_t src = 0;
  portENTER_CRITICAL(&eventMux);
  if (ramCount) {
    uint8_t newest = (uint8_t)((ramHead + EVENT_RAM - 1) % EVENT_RAM);
    src = ramLog[newest].src;
  }
  portEXIT_CRITICAL(&eventMux);
  return srcName(src);
}
