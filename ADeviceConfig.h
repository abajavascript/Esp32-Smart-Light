#ifndef ADeviceConfig_h
#define ADeviceConfig_h

#include "AButton.h"
#include "ARelay.h"
#include "ASchedule.h"
boolean readDeviceConfig(String deviceConfigNew = "");
// Empty schedulesConfigNew reads NVS or the factory list. A payload that does not
// parse is rejected: errorOut receives a short reason and the live list stays.
boolean readSchedulesConfig(String schedulesConfigNew = "", String *errorOut = nullptr);
void clearAllPreferences(void);

extern String deviceConfig;
extern String schedulesConfig;
// The live schedules are the factory list and NVS has no copy yet.
extern bool schedulesUnpublished;
// Writes the live schedules to NVS, so a later firmware with another factory list does not change them.
bool storeSchedulesConfig(void);

extern AButtonArr buttons;
extern ARelayArr relays;
extern AScheduleArr schedules;

#endif
