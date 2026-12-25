#ifndef AWiFi_h
#define AWiFi_h

//General WiFi staff
#include <WiFi.h>
#include <WiFiManager.h>

//personal passwords predefined
#include "secret.h"
//or override below
#ifndef SECRET_H
#define WM_PASSWORD "12345678" //WiFiManager refuses to start the portal with less than 8 characters
#endif

extern String mac, deviceId, ip;
extern uint32_t wifiSession; //grows each time the station gets an IP

void initDeviceId();
void initWiFi();
void handleWiFi();
//true when the station has an IP and the configuration portal is closed
bool wifiReady();
void onWifiConnect(WiFiEvent_t event, WiFiEventInfo_t info);

#endif
