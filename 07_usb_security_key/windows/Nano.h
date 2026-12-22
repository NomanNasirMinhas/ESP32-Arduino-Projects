#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>
#pragma warning(push)
// The shared Arduino encoder intentionally writes CBOR integers one byte at a time.
#pragma warning(disable:4267)
#include "../Cbor.h"
#pragma warning(pop)

namespace nano {
using Byte = unsigned char;
using Bytes = std::vector<Byte>;
using Digest = std::array<Byte,32>;
using cbor::View;
using cbor::Out;

inline constexpr GUID providerId={0x1250c28a,0x52bb,0x4dc9,{0x91,0x74,0x3c,0x46,0xee,0xc7,0x40,0x2e}};
inline constexpr wchar_t config[]=L"SOFTWARE\\Nano07Lab";
inline constexpr wchar_t title[]=L"Nano ESP32 Lab";
inline constexpr Byte model[16]={0x39,0x7a,0x21,0xea,0x2c,0x36,0x4b,0x53,0x8f,0xc2,0xab,0x96,0x72,0x8e,0xb7,0x09};

struct Error {const wchar_t *why;};
inline void require(bool ok,const wchar_t *why=L"Unexpected response from the Nano.") {
    if (!ok) throw Error{why};
}
template<class T> struct Secret {
    T value{};
    Secret()=default;
    Secret(const Secret&)=delete;
    Secret& operator=(const Secret&)=delete;
    void clear(){ SecureZeroMemory(&value,sizeof(value)); }
    ~Secret(){clear();}
};
using KeyPin=Secret<wchar_t[65]>;
using LocalPassword=Secret<wchar_t[257]>;
using UnlockKey=Secret<Digest>;
struct Binding {
    DWORD version=2;
    wchar_t sid[184]{};
    wchar_t user[257]{};
    Digest id{};
    std::array<Byte,64> publicKey{};
    Digest salt{};
    DWORD sealedSize=0;
    Byte sealed[2048]{};
};
struct Device {
    virtual Bytes exchange(const Byte *request,size_t size)=0;
    virtual ~Device()=default;
};
std::unique_ptr<Device> openNano();
void identify(Device&);
void enroll(Device&,Binding&,const wchar_t *pin);
void verify(Device&,const Binding&,const wchar_t *pin,UnlockKey&);
void sealPassword(Binding&,const UnlockKey&,const LocalPassword&);
void openPassword(const Binding&,const UnlockKey&,LocalPassword&);
Binding account(const wchar_t *name);
Binding readBinding();
}
