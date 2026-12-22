#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "Authenticator.h"
#include "Crypto.h"

namespace key {
using namespace crypto;
using cbor::Out;
using cbor::View;

// Slot numbers are part of the authenticated data. A PIN change rewraps
// the random vault key without rewriting the individual credential records.
constexpr uint8_t SLOTS=8;
struct Record {
  uint8_t id[32], rp[32], user[64], scalar[32];
  uint8_t userLen, resident;
  char name[65];
  // CTAP2 CredRandom, inside the same authenticated encrypted record as the
  // signing scalar. All zero denotes a credential without hmac-secret.
  uint8_t credRandom[32];
  ~Record() {wipe(*this);}
};
constexpr size_t V1_RECORD_SIZE=offsetof(Record,credRandom);
static_assert(V1_RECORD_SIZE==227 && sizeof(Record)==259,"Unexpected NVS layout");
struct Header {
  uint8_t salt[16];
  Sealed<32> master;
  uint8_t retries;
};

inline bool derive(const uint8_t *pinHash, const uint8_t *salt, uint8_t *kek) {
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  bool ok=!mbedtls_md_setup(&ctx,mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),1) &&
     !mbedtls_pkcs5_pbkdf2_hmac(&ctx,pinHash,16,salt,16,20000,32,kek);
  mbedtls_md_free(&ctx);
  return ok;
}

// Count Unicode scalar values in a zero-padded CTAP PIN. Reject malformed
// UTF-8, embedded zero bytes, overlong encodings and surrogate code points.
inline bool validPin(const uint8_t *p,size_t &len) {
  len=0;
  unsigned count=0;
  while (len<64 && p[len]) {
    uint8_t a=p[len++];
    unsigned extra=0;
    if (a>=0xf0 && a<=0xf4) extra=3;
    else if (a>=0xe0 && a<=0xef) extra=2;
    else if (a>=0xc2 && a<=0xdf) extra=1;
    else if (a>=0x80) return false;
    if (len+extra>=64) return false;
    if ((a==0xe0 && p[len]<0xa0) || (a==0xed && p[len]>=0xa0) ||
        (a==0xf0 && p[len]<0x90) || (a==0xf4 && p[len]>=0x90)) return false;
    while (extra--) if ((p[len++]&0xc0)!=0x80) return false;
    ++count;
  }
  for (size_t i=len;i<64;++i) if (p[i]) return false;
  return count>=4 && len<64;
}

class Vault {
  Preferences db;
  Header hdr={};
  bool configured=false, live=false;
  uint8_t failures=0, badMacs=0;
  uint32_t issued=0;
  P256 agreement;
  Secret<32> master,token;
  bool save(const Header &next) {
    if (db.putBytes("header",&next,sizeof next)!=sizeof next) return false;
    hdr=next;
    configured=true;
    return true;
  }
  Error unlock(const uint8_t *oldHash, uint8_t *dst) {
    if (!configured) return PIN_NOT_SET;
    if (!hdr.retries) return PIN_BLOCKED;
    if (failures>=3) return AUTH_BLOCKED;
    Header next=hdr;
    --next.retries;
    if (!save(next)) return OTHER; // charge a try before testing it
    Secret<32> kek;
    if (!derive(oldHash,hdr.salt,kek.b)) return OTHER;
    if (!hdr.master.open(kek.b,0xff,dst)) {
      agreement.clear();
      ++failures;
      if (!hdr.retries) return PIN_BLOCKED;
      return failures>=3 ? AUTH_BLOCKED : PIN_INVALID;
    }
    failures=0;
    next.retries=8;
    return save(next) ? OK : OTHER;
  }

public:
  bool begin() {
    if (!db.begin("nano07-v1",false)) return false;
    configured=db.isKey("header");
    return !configured || (db.getBytes("header",&hdr,sizeof hdr)==sizeof hdr && hdr.retries<=8);
  }
  bool hasPin() const {return configured;}
  void lock() {
    live=false;
    wipe(master.b);
    wipe(token.b);
  }
  void expire() {
    if (live && uint32_t(millis()-issued)>=60000) lock();
  }
  Error reset() {
    if (esp_timer_get_time()>10000000LL) return NOT_ALLOWED;
    Error up=touch(true);
    if (up!=OK) return up;
    lock();
    agreement.clear();
    if (!db.clear()) return OTHER;
    configured=false; hdr={}; failures=badMacs=0;
    return OK;
  }
  Error authorize(View mac,View protocol,View digest) {
    if (mac.exists() && mac.bytes(0)) {
      Error up=touch();
      if (up!=OK) return up;
      return configured ? PIN_INVALID : PIN_NOT_SET;
    }
    if (!configured) return PIN_NOT_SET;
    if (!hdr.retries) return PIN_BLOCKED;
    if (failures>=3 || badMacs>=3) return AUTH_BLOCKED;
    if (!mac.exists()) return PIN_REQUIRED;
    if (!protocol.is(1) || !mac.bytes(16) || !digest.bytes(32)) return INVALID_PARAMETER;
    expire();
    if (!live) return TOKEN_EXPIRED;
    if (!matchMac(token.b,digest.data,32,mac)) {
      if (++badMacs>=3) {lock(); return AUTH_BLOCKED;}
      return AUTH_INVALID;
    }
    badMacs=0;
    return OK;
  }

  Error pin(View req, Out &out) {
    auto cmd=req.get(2);
    if (cmd.is(1)) {
      out.map(1); out.num(3); out.num(configured ? hdr.retries : 8);
      return OK;
    }
    if (!req.get(1).is(1)) return INVALID_PARAMETER;
    if (cmd.is(2)) {
      if (!agreement.generate()) return OTHER;
      out.map(1); out.num(1);
      return agreement.cose(out,-25) ? OK : OTHER;
    }
    if (!cmd.is(3) && !cmd.is(4) && !cmd.is(5)) return INVALID_PARAMETER;
    if (cmd.is(3) && configured) return AUTH_INVALID;
    if (!cmd.is(3) && !configured) return PIN_NOT_SET;
    if (configured && !hdr.retries) return PIN_BLOCKED;
    if (failures>=3 || badMacs>=3) return AUTH_BLOCKED;
    auto oldEnc=req.get(6),newEnc=req.get(5);
    if (!cmd.is(3) && !oldEnc.bytes(16)) return INVALID_PARAMETER;
    if (!cmd.is(5) && !newEnc.bytes(64)) return PIN_POLICY;
    Secret<32> shared, root;
    if (!agreement.shared(req.get(3),shared.b)) return INVALID_PARAMETER;
    if (!cmd.is(5)) {
      uint8_t msg[80];
      memcpy(msg,newEnc.data,64);
      if (cmd.is(4)) memcpy(msg+64,oldEnc.data,16);
      if (!matchMac(shared.b,msg,cmd.is(4) ? 80 : 64,req.get(4))) return AUTH_INVALID;
    }
    lock();
    if (!cmd.is(3)) {
      Secret<16> oldHash;
      if (!pinCipher(false,shared.b,oldEnc.data,16,oldHash.b)) return OTHER;
      Error e=unlock(oldHash.b,root.b);
      if (e!=OK) return e;
    }
    if (cancelled()) return CANCEL;
    if (cmd.is(5)) {
      uint8_t encrypted[32];
      esp_fill_random(token.b,32);
      if (!pinCipher(true,shared.b,token.b,32,encrypted)) return OTHER;
      memcpy(master.b,root.b,32);
      issued=millis(); live=true;
      out.map(1); out.num(2); out.bytes(encrypted,32);
      return OK;
    }
    Secret<64> plain;
    Secret<32> newHash,kek;
    size_t len=0;
    if (!pinCipher(false,shared.b,newEnc.data,64,plain.b)) return OTHER;
    if (!validPin(plain.b,len)) return PIN_POLICY;
    if (!hash(plain.b,len,newHash.b)) return OTHER;
    Error up=touch();
    if (up!=OK) return up;
    Header next={};
    next.retries=8;
    esp_fill_random(next.salt,sizeof next.salt);
    if (cmd.is(3)) esp_fill_random(root.b,32);
    if (!derive(newHash.b,next.salt,kek.b) || !next.master.seal(kek.b,0xff,root.b)) return OTHER;
    if (cancelled()) return CANCEL;
    agreement.clear();
    return save(next) ? OK : OTHER;
  }

  // Only called for an assertion after PIN verification and physical approval.
  Error hmacOutput(const Record &r,View args,Out &auth) {
    auto enc=args.get(2),protocol=args.get(4);
    if ((!enc.bytes(32) && !enc.bytes(64)) || (protocol.exists() && !protocol.is(1)))
      return INVALID_PARAMETER;
    Secret<32> shared;
    if (!agreement.shared(args.get(1),shared.b) ||
        !matchMac(shared.b,enc.data,enc.n,args.get(3))) return AUTH_INVALID;
    Secret<64> salts,outputs;
    if (!pinCipher(false,shared.b,enc.data,enc.n,salts.b)) return OTHER;
    for (size_t off=0;off<enc.n;off+=32) {
      if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),r.credRandom,
                          32,salts.b+off,32,outputs.b+off)) return OTHER;
    }
    uint8_t encrypted[64];
    if (!pinCipher(true,shared.b,outputs.b,enc.n,encrypted)) return OTHER;
    auth.map(1); auth.text("hmac-secret"); auth.bytes(encrypted,enc.n);
    return auth.ok ? OK : OTHER;
  }
  // -1 means a storage error, 0 an empty slot, 1 a decrypted record.
  int read(uint8_t i, Record &r) {
    if (!live || i>=SLOTS) return -1;
    char name[]={'k',char('0'+i),0};
    if (!db.isKey(name)) return 0;
    if (db.getBytesLength(name)==sizeof(Sealed<V1_RECORD_SIZE>)) {
      Sealed<V1_RECORD_SIZE> legacy;
      wipe(r.credRandom);
      if (db.getBytes(name,&legacy,sizeof legacy)!=sizeof legacy ||
          !legacy.open(master.b,i,reinterpret_cast<uint8_t*>(&r))) return -1;
    } else {
      Sealed<sizeof(Record)> box;
      if (db.getBytes(name,&box,sizeof box)!=sizeof box ||
          !box.open(master.b,i,reinterpret_cast<uint8_t*>(&r))) return -1;
    }
    return r.userLen>0 && r.userLen<=64 && r.name[64]==0 ? 1 : -1;
  }
  bool write(uint8_t i,const Record &r) {
    if (!live || i>=SLOTS) return false;
    char name[]={'k',char('0'+i),0};
    const uint8_t empty[32]={};
    if (!memcmp(r.credRandom,empty,32)) {
      Sealed<V1_RECORD_SIZE> box;
      return box.seal(master.b,i,reinterpret_cast<const uint8_t*>(&r)) &&
          db.putBytes(name,&box,sizeof box)==sizeof box;
    }
    Sealed<sizeof(Record)> box;
    return box.seal(master.b,i,reinterpret_cast<const uint8_t*>(&r)) &&
           db.putBytes(name,&box,sizeof box)==sizeof box;
  }
  bool counter(uint32_t &count) {
    count=db.getUInt("count",0);
    if (count==UINT32_MAX) return false;
    return db.putUInt("count",++count)==4;
  }
};
}
