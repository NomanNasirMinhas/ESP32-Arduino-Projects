#pragma once
#ifdef ARDUINO
#error Host simulator cannot be included in a firmware build
#endif
#include <cstdint>
#include <cstring>
#include <chrono>
inline int64_t esp_timer_get_time() {
  using namespace std::chrono;
  static auto boot=steady_clock::now();
  return duration_cast<microseconds>(steady_clock::now()-boot).count();
}
inline uint32_t millis() {return esp_timer_get_time()/1000;}
