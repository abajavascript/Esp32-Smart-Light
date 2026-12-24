#ifndef ADiagnostics_h
#define ADiagnostics_h

#include <Arduino.h>

class FirebaseJson;

// What only the sketch can know. Fields left empty or 0 are not reported.
struct ADiagnosticsApp {
  const char *deviceType = nullptr;
  const char *firmwareVersion = nullptr;
  // Fill these only when the sketch has already mounted a filesystem.
  uint32_t filesystemTotalBytes = 0;
  uint32_t filesystemUsedBytes = 0;
};

// Adds the hardware and runtime fields to json. Makes no network request and starts no peripheral.
// A field the chip or the core cannot provide is left out. updatedAt belongs to the publisher.
void diagnosticsCollect(FirebaseJson &json, const ADiagnosticsApp &app);

#endif
