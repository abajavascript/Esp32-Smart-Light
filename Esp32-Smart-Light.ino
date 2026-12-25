#include "ADeviceConfig.h"
#include "AWiFi.h"
#include "ABasicOTA.h"
#include "ANTPTime.h"
#include "AFirebase.h"
#include "ATimerInterrupt.h"
#include "AButton.h"
#include "ARelay.h"
#include "ASchedule.h"
#include "AEventLog.h"

//General configuration        
//aaaaaaaaaa #define UPDATE_INTERVAL 600// 60 //interval in seconds to update sensors
#define UPDATE_INTERVAL (60*60*24*30)// Тестово раз вмісяць
//Below a minute with a margin: a request that times out delays loop(), and a midnight schedule fires only during 00:00
#define UPDATE_SCHEDULES_INTERVAL 20 //interval in seconds to process schedules
#define UPLOAD_RETRY_INTERVAL 30 //interval in seconds to repeat a failed upload
uint32_t updateTiming, updateSchedulesTiming;
bool uploadPending = true; //relay state not yet stored in Firebase; true at boot for the first upload
uint32_t uploadFailedAt;

 
void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);

  eventLogBegin();

  readDeviceConfig();

  readSchedulesConfig();

  //Reset reason reaches NVS before the Wi-Fi startup delay.
  eventLogBoot((uint16_t)relays.relayStatusAll());

  //Buttons live from the timer ISR. Start it before WiFiManager: a missing
  //router holds setup() until the connection attempt times out.
  initTimerInterrupt();

  initDeviceId();

  //OTA and Firebase start from loop() when the station gets an IP
  initBasicOTA();
  initWiFi();

  updateTiming = millis();
  uploadFailedAt = millis() - UPLOAD_RETRY_INTERVAL * 1000;
  //to force immediate execution (after 3 second)
  updateSchedulesTiming = millis() - UPDATE_SCHEDULES_INTERVAL * 1000 + 3 * 1000;
  Serial.printf("[%lu] Setup done\n", millis());
}

void loop() {
  static bool loopStarted = false;
  if (!loopStarted) {
    loopStarted = true;
    Serial.printf("[%lu] Loop started\n", millis());
  }

  //Configuration portal and Wi-Fi reconnect
  handleWiFi();

  //Handle OTA requests if needed
  handleBasicOTA();

  //Handle Firebase start and authentication
  handleFirebase();

  //process al schedules
  if (millis() - updateSchedulesTiming > UPDATE_SCHEDULES_INTERVAL * 1000) {
    Serial.println("Start process schedules ! ");
    updateSchedulesTiming = millis();
    if (schedules.process()){
      Serial.println("Schedules changed relay status ! ");
      portENTER_CRITICAL_ISR(&timerMux);
      relayStatusChanged = true;
      portEXIT_CRITICAL_ISR(&timerMux);
    }
  }

  //Process commands received from webapp
  if (fbCommandResetReceived) {
    resetConfigAndSchedules();
  }
  //These need Firebase. If the connection was lost after the command, they wait for it.
  if (fbCommandWaiting() && fbReady()) {
    if (fbCommandSaveConfigReceived && fbCommandSaveSchedulesReceived) {
      saveConfigToFirebase();
      saveSchedulesToFirebase();
    }
    if (fbCommandLoadConfigReceived && fbCommandLoadSchedulesReceived) {
      loadConfigFromFirebase();
      loadSchedulesFromFirebase();
    }
    if (fbCommandSaveConfigReceived) {
      saveConfigToFirebase();
    }
    if (fbCommandLoadConfigReceived) {
      loadConfigFromFirebase();
    }
    if (fbCommandSaveSchedulesReceived) {
      saveSchedulesToFirebase();
    }
    if (fbCommandLoadSchedulesReceived) {
      loadSchedulesFromFirebase();
    }
  }

  //Persist and upload before the early return, so an idle loop still drains the journal.
  eventLogService();

  //wait for some period of second to collect and upload sensors only onece per UPDATE_INTERVAL seconds
  //or to repeat an upload that was not possible earlier, so changes made offline reach Firebase
  bool uploadDue = uploadPending && (millis() - uploadFailedAt >= UPLOAD_RETRY_INTERVAL * 1000) && fbReady();
  if ((millis() - updateTiming < UPDATE_INTERVAL * 1000) && (!fbCommandRefreshReceived) && (!fbCommandSetReceived) && (!relayStatusChanged) && (!uploadDue)) return;
  updateTiming = millis();

  if (relayStatusChanged) {
    Serial.println("");
    Serial.println("Button pressed and Relay state changed ! ");
    Serial.println(relays.relayStatusAllStr());
    portENTER_CRITICAL(&timerMux);
    relayStatusChanged = false;
    portEXIT_CRITICAL(&timerMux);
  }  

  //Take the commands now, so one that arrives during the uploads below is left for the next pass
  bool refreshRequested = fbCommandRefreshReceived;
  bool diagnosticsRequested = false;
  if (refreshRequested) {
    fbCommandRefreshReceived = false;
    diagnosticsRequested = fbCommandDiagnosticsReceived;
    fbCommandDiagnosticsReceived = false;
  }
  bool setRequested = fbCommandSetReceived;
  fbCommandSetReceived = false;

  if (setRequested) {
    uint16_t beforeMask = (uint16_t)relays.relayStatusAll();
    relays.relaySetStatusAll(fbCommandSetNewState);
    uint16_t afterMask = (uint16_t)relays.relayStatusAll();
    if (beforeMask != afterMask) eventLogPushSet(beforeMask, afterMask);
  }
  
  //Only a refresh command gets here. Runs first because it also stores ip.
  String diagnosticsError;
  if (refreshRequested) fbStoreDiagnostics(diagnosticsRequested, diagnosticsError);

  uploadPending = !fbStoreSensorData();
  if (uploadPending) uploadFailedAt = millis();
  Serial.printf("Function fbStoreSensorData execution time: %u\n", millis() - updateTiming);

  //A newer command already replaced this one in Firebase; its own pass will answer
  if ((refreshRequested || setRequested) && !fbCommandWaiting()) {
    if (diagnosticsError.length()) fbFailCommand(diagnosticsError);
    else fbClearCommand();
  }
  
}
