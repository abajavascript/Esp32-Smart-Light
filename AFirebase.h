#ifndef AFirebase_h
#define AFirebase_h

#include "AWiFi.h"
#include "ANTPTime.h"
#include "AEventLog.h"
#include "ADiagnostics.h"

//Firebase related
#include <FirebaseESP32.h>
#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>

//personal passwords predefined
#include "secret.h"
//or override below
#ifndef SECRET_H
#define API_KEY "fire base api key"
#define USER_EMAIL "user@server.com"
#define USER_PASSWORD "123456"
#define DATABASE_URL "https://database name.firebaseio.com" 
#endif

/********* Firebase **************/
/* Define the Firebase Data object */
FirebaseData fbdo;
FirebaseData stream;
/* Define the FirebaseAuth data for authentication data */
FirebaseAuth auth;
/* Define the FirebaseConfig data for config data */
FirebaseConfig config;
volatile bool fbCommandRefreshReceived = false;
volatile bool fbCommandDiagnosticsReceived = false; //set only by a live "refresh", never by one replayed on stream connect
volatile bool fbCommandResetReceived = false;
volatile bool fbCommandSaveConfigReceived = false;
volatile bool fbCommandLoadConfigReceived = false;
volatile bool fbCommandSaveSchedulesReceived = false;
volatile bool fbCommandLoadSchedulesReceived = false;
volatile bool fbCommandSetReceived = false;
volatile uint32_t fbCommandSetNewState = 0;

String startTime = "";

enum FbState { FB_IDLE, FB_AUTH, FB_RUNNING };
static FbState fbState = FB_IDLE; //used by loop() only
static volatile bool fbAuthDone = false;
static TaskHandle_t fbAuthTaskHandle = NULL;

#define FB_AUTH_RETRY_INTERVAL 10000 //ms between sign-in attempts
#define FB_REFRESH_PAUSE 60000 //ms to leave Firebase alone after a token refresh that hung on the network

//The only check to use before a Firebase call. Never call Firebase.ready() from loop() directly:
//before the first token it does not return until the sign-in succeeds.
bool fbReady() {
  static bool paused = false;
  static uint32_t pausedAt = 0;
  if (fbState != FB_RUNNING || !wifiReady()) return false;
  if (paused && millis() - pausedAt < FB_REFRESH_PAUSE) return false;
  uint32_t started = millis();
  bool ready = Firebase.ready();
  paused = !ready && millis() - started > 1000;
  pausedAt = millis();
  return ready;
}

static bool fbPutString(const char *what, const String &path, const String &value) {
  bool ok = Firebase.setString(fbdo, path.c_str(), value.c_str());
  Serial.printf("%s to %s... %s\n", what, path.c_str(), ok ? "ok" : fbdo.errorReason().c_str());
  return ok;
}

//Stops at the first failure: without internet every further request would block until its timeout.
//The caller repeats the upload later.
bool fbStoreSensorData(void){
  //upload to DB

  if (!fbReady()) return false;

  String currentPath;

  String timePath =  getTimeAsPath(); // yyyy/mm/dd/hh/nn or empty is error
  if (!timePath.length()) return false;
  Serial.printf("Processing Device = %s\n", deviceId.c_str());

  if (startTime == ""){
    if (!fbPutString("Store start time", "/sensors/" + deviceId + "/start/time", timePath)) return false;
    if (!fbPutString("Store sensor id", "/sensorsList/" + deviceId + "/mac", mac)) return false;
    if (!fbPutString("Insert uptime information", "/uptime/" + deviceId + "/" + timePath + "/last_time", timePath)) return false;
    startTime = timePath;//update start time when new sensors added
  } else {
    if (!fbPutString("Update uptime information", "/uptime/" + deviceId + "/" + startTime + "/last_time", timePath)) return false;
  }

  if (ip == "") {
    String currentIp = WiFi.localIP().toString();
    if (!fbPutString("Store sensor IP", "/sensorsList/" + deviceId + "/ip", currentIp)) return false;
    ip = currentIp;
  }

  const char *src = eventLogLatestSrc();
  FirebaseJson jsonR;
  jsonR.set("r", relays.relayStatusAllStr());
  if (src[0]) jsonR.set("src", String(src));
  currentPath = "/relays/" + deviceId + "/" + timePath;
  bool ok = Firebase.set/*Async*/(fbdo, currentPath.c_str(), jsonR);
  Serial.printf("Strore relay state to %s... %s\n", currentPath.c_str(), ok ? "ok" : fbdo.errorReason().c_str());
  if (!ok) return false;

  FirebaseJson jsonRL;
  jsonRL.set("r", relays.relayStatusAllStr());
  jsonRL.set("time", timePath);
  if (src[0]) jsonRL.set("src", String(src));
  currentPath = "/sensors/" + deviceId + "/last";
  ok = Firebase.set/*Async*/(fbdo, currentPath.c_str(), jsonRL);
  Serial.printf("Strore last relay status and time to %s... %s\n", currentPath.c_str(), ok ? "ok" : fbdo.errorReason().c_str());

  return ok;
}

//Writes the current ip and the whole diagnostics object in one request. mac, position and other children stay.
//On failure returns false and fills reason.
bool fbStoreDiagnostics(bool live, String &reason) {
  if (!live) {
    reason = "diagnostics skipped, send refresh again";
    return false;
  }
  if (!fbReady() || !deviceId.length()) {
    reason = "diagnostics not connected";
    return false;
  }

  ADiagnosticsApp app;
  app.deviceType = "Esp32-Smart-Light";

  FirebaseJson diagnostics;
  diagnosticsCollect(diagnostics, app);
  //Firebase replaces this with its own Unix time in milliseconds
  FirebaseJson serverTime;
  serverTime.add(".sv", "timestamp");
  diagnostics.add("updatedAt", serverTime);

  String currentIp = WiFi.localIP().toString();
  FirebaseJson json;
  json.add("ip", currentIp);
  json.add("diagnostics", diagnostics);

  String currentPath = "/sensorsList/" + deviceId;
  bool ok = Firebase.updateNode(fbdo, currentPath.c_str(), json);
  if (ok) ip = currentIp; //fbStoreSensorData has no need to write it again
  else reason = "diagnostics " + fbdo.errorReason();
  Serial.printf("Store diagnostics to %s... %s\n", currentPath.c_str(), ok ? "ok" : reason.c_str());
  return ok;
}

bool fbCommandWaiting(void) {
  return fbCommandRefreshReceived || fbCommandResetReceived || fbCommandSetReceived ||
         fbCommandSaveConfigReceived || fbCommandLoadConfigReceived ||
         fbCommandSaveSchedulesReceived || fbCommandLoadSchedulesReceived;
}

void fbClearCommandFlags(void) {
  fbCommandRefreshReceived = false;
  fbCommandDiagnosticsReceived = false;
  fbCommandResetReceived = false;
  fbCommandSaveConfigReceived = false;
  fbCommandLoadConfigReceived = false;
  fbCommandSaveSchedulesReceived = false;
  fbCommandLoadSchedulesReceived = false;
  fbCommandSetReceived = false;
}

void fbClearCommand(void) {
  fbClearCommandFlags();

  if (fbReady()) {
    String timePath =  getTimeAsPath(); // yyyy/mm/dd/hh/nn or empty is error
    Serial.printf("Clear reresh command ... %s\n", Firebase.setString(fbdo, String("/commands/" + mac).c_str(), String("Done " + timePath).c_str()) ? "ok" : fbdo.errorReason().c_str());
  }
}

void fbFailCommand(const String &reason) {
  fbClearCommandFlags();

  if (fbReady()) {
    Serial.printf("Command error ... %s\n", Firebase.setString(fbdo, String("/commands/" + mac).c_str(), String("Error " + reason).c_str()) ? "ok" : fbdo.errorReason().c_str());
  }
}

void fbWriteScheduleStatus(const String &status) {
  if (!fbReady()) return;
  String path = "/sensors/" + deviceId + "/scheduleStatus";
  Serial.printf("Schedule status to %s... %s\n", path.c_str(), Firebase.setString(fbdo, path.c_str(), status.c_str()) ? "ok" : fbdo.errorReason().c_str());
}

void firebaseStreamCallback(StreamData data) {
  Serial.println("Function : firebaseStreamCallback:");
  Serial.printf("sream path : %s\nevent path : %s\ndata type : %s\nevent type : %s\n",
                data.streamPath().c_str(),
                data.dataPath().c_str(),
                data.dataType().c_str(),
                data.eventType().c_str());
  Serial.print("data : ");
  printResult(data); //see addons/RTDBHelper.h

  //This is the size of stream payload received (current and max value)
  //Max payload size is the payload size under the stream path since the stream connected
  //and read once and will not update until stream reconnection takes place.
  //This max value will be zero as no payload received in case of ESP8266 which
  //BearSSL reserved Rx buffer size is less than the actual stream payload.
  Serial.printf("Received stream payload size: %d (Max. %d)\n\n", data.payloadLength(), data.maxPayloadLength());

  //Due to limited of stack memory, do not perform any task that used large memory here especially starting connect to server.
  //Just set this flag and check it status later.
  
  //Only the value of /commands/<own mac> is a command for this device
  if (!mac.length() || !data.streamPath().endsWith("commands/" + mac) || data.dataPath() != "/") {
    Serial.println("Command ignored: not addressed to this device");
    return;
  }

  if (data.dataTypeEnum() != fb_esp_rtdb_data_type_string) return;
  String str = data.to<String>();

  if (str == "refresh") { //command that request update firebase realtime database with fresh information about relay state
    //On every connect the stream first sends the value already stored, which can be an old command.
    //maxPayloadLength restarts on connect, so that first value is the longest so far. A live "refresh" is
    //shorter than the "Done ..." or "Error ..." it replaces.
    bool replayed = data.payloadLength() >= data.maxPayloadLength();
    if (!replayed) fbCommandDiagnosticsReceived = true;
    fbCommandRefreshReceived = true; //last: loop() reads the flag above after this one
  }
  
  if (str == "reset") //command that clear information in EEPROM sort of factory reset. Hardcoded defaults will be used
    fbCommandResetReceived = true;
  
  if (str == "save-config") //command to save Device Config JSON to Firebase
    fbCommandSaveConfigReceived = true;
  if (str == "save-schedules") //command to save Schedules configuration to Firebase
    fbCommandSaveSchedulesReceived = true;
  if (str == "save") {//command to save Device Config and Schedules to Firebase
    fbCommandSaveConfigReceived = true;
    fbCommandSaveSchedulesReceived = true;
  }
  
  if (str == "load-config") //command to load Device Config from Firebase
    fbCommandLoadConfigReceived = true;
  if (str == "load-schedules") //command to load Schedules from Firebase
    fbCommandLoadSchedulesReceived = true;
  if (str == "load") {//command to load Device Config and Schedules from Firebase
    fbCommandLoadConfigReceived = true;
    fbCommandLoadSchedulesReceived = true;
  }
  
  if (str.startsWith("set:")) { //set On/Off relays 1-On, 0-Off, Other-Off
    fbCommandSetReceived = true;
    fbCommandSetNewState = 0;
    for (int i = 4; i < str.length(); i++) {
      fbCommandSetNewState = fbCommandSetNewState << 1;
      if (str[i] == '1') fbCommandSetNewState |= 1;
    }
  }
}

void firebaseStreamTimeoutCallback(bool timeout) {
  //Serial.printf("Function : firebaseStreamTimeoutCallback: %u\n", millis());
  if (timeout)
    Serial.println("Firebase stream timed out, resuming...\n");

  if (!stream.httpConnected())
    Serial.printf("Firebase error code: %d, reason: %s\n\n", stream.httpCode(), stream.errorReason().c_str());
}

//The library repeats a failed sign-in at once and forever. Holding the task here paces the attempts and,
//while Wi-Fi is down, keeps the library from starting a request it would never finish.
static void fbTokenStatusCallback(TokenInfo info) {
  tokenStatusCallback(info); //see addons/TokenHelper.h
  if (info.status != token_status_error || xTaskGetCurrentTaskHandle() != fbAuthTaskHandle) return;
  do {
    vTaskDelay(pdMS_TO_TICKS(FB_AUTH_RETRY_INTERVAL));
  } while (!wifiReady());
}

//First sign-in. Firebase.ready() blocks until a token arrives, so it must not run in loop().
//loop() does not touch Firebase until fbAuthDone is set. Later token refreshes are single bounded requests.
static void fbAuthTask(void *) {
  Firebase.begin(&config, &auth);
  while (!Firebase.ready()) vTaskDelay(pdMS_TO_TICKS(500));
  fbAuthTaskHandle = NULL;
  fbAuthDone = true;
  vTaskDelete(NULL);
}

static bool startFirebaseAuth(void){
  //Firebase initialization
  Serial.printf("Firebase Client v%s\n\n", FIREBASE_CLIENT_VERSION);
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  Firebase.reconnectWiFi(false); //handleWiFi() is the only one who reconnects
  fbdo.setResponseSize(4096);
  #if defined(ESP8266)
    // required for large file data, increase Rx size as needed.
    fbdo.setBSSLBufferSize(2048 /* Rx buffer size in bytes from 512 - 16384 */, 512 /* Tx buffer size in bytes from 512 - 16384 */);
  #endif
  // Assign the callback function for the long running token generation task 
  config.token_status_callback = fbTokenStatusCallback;
  // Assign the maximum retry of token generation 
  config.max_token_generation_retry = 5;
  // Report a lost connection quickly, so that fbTokenStatusCallback holds the sign-in
  config.timeout.tokenGenerationError = 1000;
  return xTaskCreatePinnedToCore(fbAuthTask, "fbAuth", 8192, NULL, 1, &fbAuthTaskHandle, 1) == pdPASS;
}

//Once per boot. After that the library restores the stream itself when the connection is back.
static void startFirebaseStream(void){
  String path = "/commands/" + mac;
  //create path for commands listener before
  fbPutString("Initializing command path", path, "Initializing commands");
  //listener on data change
  Serial.printf("[%lu] Firebase: listening to %s\n", millis(), path.c_str());
  if (!Firebase.beginStream(stream, path))
    Serial.printf("Firebase listen sream begin error, %s\n\n", stream.errorReason().c_str());
  Firebase.setStreamCallback(stream, firebaseStreamCallback, firebaseStreamTimeoutCallback);
}

//Factory schedules run on the device, so the web app has to show them too.
//The device is the source of truth: the live schedules are what runs locally, so Firebase must mirror them.
static void publishDefaultSchedules(void){
  static bool failed = false;
  static uint32_t failedAt = 0;

  if (!schedulesUnpublished || fbCommandWaiting()) return;
  if (failed && millis() - failedAt < 30000) return;
  if (!fbReady()) return;

  String path = "/sensors/" + deviceId + "/schedules";
  FirebaseJson json;
  bool ok = json.setJsonData(schedulesConfig) && Firebase.set(fbdo, path.c_str(), json);
  Serial.printf("Publish default schedules to %s... %s\n", path.c_str(), ok ? "ok" : fbdo.errorReason().c_str());
  failed = !ok;
  failedAt = millis();
  if (!ok) return;

  schedulesUnpublished = false;
  if (!storeSchedulesConfig()) Serial.println("Default schedules not saved to NVS");
}

//Called from loop(). Brings Firebase up once, after the first station IP, then keeps the token fresh.
void handleFirebase(void){
  static bool startFailed = false;
  static uint32_t startFailedAt = 0;

  if (!wifiReady() || !mac.length() || !deviceId.length()) return;

  switch (fbState) {
    case FB_IDLE:
      if (startFailed && millis() - startFailedAt < FB_AUTH_RETRY_INTERVAL) return;
      startFailed = !startFirebaseAuth();
      startFailedAt = millis();
      Serial.printf("[%lu] Firebase: sign-in %s\n", millis(), startFailed ? "task not created" : "started");
      if (!startFailed) fbState = FB_AUTH;
      break;
    case FB_AUTH:
      if (!fbAuthDone) return;
      Serial.printf("[%lu] Firebase: signed in\n", millis());
      startFirebaseStream();
      fbState = FB_RUNNING;
      break;
    case FB_RUNNING:
      if (fbReady()) publishDefaultSchedules();
      break;
  }
}

void saveConfigToFirebase(void) {
  String currentPath = "/sensors/" + deviceId + "/config";

  FirebaseJson deviceConfigJson;
  deviceConfigJson.setJsonData(deviceConfig);
  Serial.printf("Strore config to %s... %s\n", currentPath.c_str(), Firebase.set/*Async*/(fbdo, currentPath.c_str(), deviceConfigJson) ? "ok" : fbdo.errorReason().c_str());

  fbClearCommand();
}

void loadConfigFromFirebase(void) {
  String currentPath = "/sensors/" + deviceId + "/config";

  bool res = Firebase.getJSON(fbdo, currentPath.c_str());
  // to<String>() is empty for a JSON node; the body is in payload().
  String payload = res ? fbdo.payload() : String();
  String reason = res ? String() : fbdo.errorReason();
  Serial.printf("Load config from %s... %s\n", currentPath.c_str(), res ? "ok" : reason.c_str());
  if (!res) {
    fbFailCommand(reason);
    return;
  }
  payload.trim();
  uint16_t beforeMask = (uint16_t)relays.relayStatusAll();
  if (!payload.length() || !readDeviceConfig(payload)) {
    fbFailCommand(payload.length() ? "bad config" : "empty payload");
    return;
  }
  eventLogConfig(beforeMask, (uint16_t)relays.relayStatusAll(), "load");

  fbClearCommand();
}

void saveSchedulesToFirebase(void) {
  String currentPath = "/sensors/" + deviceId + "/schedules";

  FirebaseJson schedulesConfigJson;
  schedulesConfigJson.setJsonData(schedulesConfig);
  Serial.printf("Strore schedules to %s... %s\n", currentPath.c_str(), Firebase.set/*Async*/(fbdo, currentPath.c_str(), schedulesConfigJson) ? "ok" : fbdo.errorReason().c_str());

  fbClearCommand();
}

void loadSchedulesFromFirebase(void) {
  String currentPath = "/sensors/" + deviceId + "/schedules";

  bool res = Firebase.getJSON(fbdo, currentPath.c_str());
  String payload = res ? fbdo.payload() : String();
  String reason = res ? String() : fbdo.errorReason();
  Serial.printf("Load schedules from %s... %s\n", currentPath.c_str(), res ? "ok" : reason.c_str());
  if (!res) {
    fbWriteScheduleStatus(reason);
    fbFailCommand(reason);
    return;
  }
  payload.trim();
  if (!payload.length()) {
    fbWriteScheduleStatus("empty payload");
    fbFailCommand("empty payload");
    return;
  }

  String error;
  if (!readSchedulesConfig(payload, &error)) {
    if (!error.length()) error = "bad schedule";
    fbWriteScheduleStatus(error);
    fbFailCommand(error);
    return;
  }

  fbWriteScheduleStatus(String(schedules.getLength()));
  fbClearCommand();
}

void resetConfigAndSchedules(void) {
  uint16_t beforeMask = (uint16_t)relays.relayStatusAll();
  clearAllPreferences();
  if (readDeviceConfig()) {
    eventLogConfig(beforeMask, (uint16_t)relays.relayStatusAll(), "reset");
  }
  readSchedulesConfig();

  fbClearCommand();
}

#endif
