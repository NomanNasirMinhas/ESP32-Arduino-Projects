// Arduino Nano ESP32 (ABX00083). Use the normal TinyUSB mode.
// The transport is registered before Arduino starts USB. No keyboard or radios.
#include "Authenticator.h"
#include "Transport.h"

void setup() {
  nano::begin();
}

void loop() {
  nano::poll();
}
