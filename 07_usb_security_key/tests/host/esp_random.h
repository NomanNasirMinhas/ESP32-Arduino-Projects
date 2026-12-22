#pragma once
#include <random>
inline void esp_fill_random(void *dst, size_t count) {
  static std::random_device random;
  auto p=static_cast<uint8_t*>(dst);
  while (count--) *p++=uint8_t(random());
}
