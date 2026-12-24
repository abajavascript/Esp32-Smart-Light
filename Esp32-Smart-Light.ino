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
#define UPDATE_SCHEDULES_INTERVAL 60 //interval in seconds to process schedules
#define RECONNECT_WIFI_INTERVAL 900// check WiFi and reconnect every 15 min
uint32_t updateTiming, updateSchedulesTiming;
uint32_t reconnectWiFiMillis;

 
void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);

  eventLogBegin();

  readDeviceConfig();

  readSchedulesConfig();

  //Reset reason reaches NVS before the Wi-Fi startup delay.
  eventLogBoot((uint16_t)relays.relayStatusAll());

  //Buttons live from the timer ISR. Start it before WiFiManager: a missing
  //router holds setup() on the config portal for up to 180 s.
  initTimerInterrupt();

  initWiFi();  
  //to force WiFi reconnect in loop, because router has 2-3 min to startup (after 3 minutes)
  reconnectWiFiMillis = millis() - RECONNECT_WIFI_INTERVAL * 1000 + 3 * 60 * 1000;

  initBasicOTA();

  initFirebase();

  //to force immediate execution (after 3 second)
  updateTiming = millis() - UPDATE_INTERVAL * 1000 + 3 * 1000;
  updateSchedulesTiming = millis() - UPDATE_SCHEDULES_INTERVAL * 1000 + 3 * 1000;
}

void loop() {
  //Handle OTA requests if needed
  handleBasicOTA();

  handleWiFi();

  //Handle Firebase reconnect
  Firebase.ready();// Firebase.ready() should be called repeatedly to handle authentication tasks.

  //check WiFi and reconnect if needed - looks that it reconnects without this code with checkWiFi
  if (millis() - reconnectWiFiMillis > RECONNECT_WIFI_INTERVAL * 1000){
    checkWiFi();
    reconnectWiFiMillis = millis();
  }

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

  //Persist and upload before the early return, so an idle loop still drains the journal.
  eventLogService();

  //wait for some period of second to collect and upload sensors only onece per UPDATE_INTERVAL seconds
  if ((millis() - updateTiming < UPDATE_INTERVAL * 1000) && (!fbCommandRefreshReceived) && (!fbCommandSetReceived) && (!relayStatusChanged)) return;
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

  fbStoreSensorData();
  Serial.printf("Function fbStoreSensorData execution time: %u\n", millis() - updateTiming);

  //A newer command already replaced this one in Firebase; its own pass will answer
  if ((refreshRequested || setRequested) && !fbCommandWaiting()) {
    if (diagnosticsError.length()) fbFailCommand(diagnosticsError);
    else fbClearCommand();
  }
  
}
