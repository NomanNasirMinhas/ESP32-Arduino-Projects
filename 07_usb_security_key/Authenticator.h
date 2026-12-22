#pragma once
#include <stdint.h>
#include <stddef.h>

namespace key {
constexpr size_t MAX_MSG=2048;
enum Error : uint8_t {
  OK=0, INVALID_COMMAND=1, INVALID_PARAMETER=2, INVALID_LENGTH=3,
  INVALID_CBOR=0x12, MISSING=0x14, EXCLUDED=0x19, UNSUPPORTED_ALG=0x26,
  DENIED=0x27, FULL=0x28, UNSUPPORTED_OPTION=0x2b, INVALID_OPTION=0x2c,
  CANCEL=0x2d, NO_CREDENTIAL=0x2e, TIMEOUT=0x2f, NOT_ALLOWED=0x30,
  PIN_INVALID=0x31, PIN_BLOCKED=0x32, AUTH_INVALID=0x33, AUTH_BLOCKED=0x34,
  PIN_NOT_SET=0x35, PIN_REQUIRED=0x36, PIN_POLICY=0x37, TOKEN_EXPIRED=0x38,
  OTHER=0x7f
};
bool begin();
void expire();
size_t transact(uint32_t channel, const uint8_t *request,size_t n,uint8_t *response);
// Board-specific interaction. No serial or USB command can supply a touch.
Error touch(bool resetting=false);
bool cancelled();
}
