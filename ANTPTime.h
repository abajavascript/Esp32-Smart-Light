#ifndef ANTPTime_h
#define ANTPTime_h

time_t getNow(void);
// Last NTP sample plus elapsed millis. No network call; 0 until this session has synced.
time_t getCachedNow(void);
String getTimeAsPath(void);
time_t getSunriseTime(time_t t);
time_t getSunsetTime(time_t t);


#endif
