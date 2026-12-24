#ifndef AEventLog_h
#define AEventLog_h

#include <Arduino.h>

// Why a relay mask changed. The timer ISR only fills a RAM slot.
// loop() persists the newest events and uploads them; it never runs from the ISR.
void eventLogBegin();
void eventLogBoot(uint16_t maskAfter);
void eventLogConfig(uint16_t beforeMask, uint16_t afterMask, const char *note);
void eventLogPushSet(uint16_t beforeMask, uint16_t afterMask);
void eventLogPushSchedule(const char *description, uint16_t beforeMask, uint16_t afterMask);
void IRAM_ATTR eventLogPushButtonIsr(uint8_t buttonIndex, uint8_t click, uint16_t beforeMask, uint16_t afterMask, uint8_t width);
void eventLogService();
// "boot", "button", "schedule", "set", "config", or "" when the log is empty.
const char *eventLogLatestSrc();

#endif
