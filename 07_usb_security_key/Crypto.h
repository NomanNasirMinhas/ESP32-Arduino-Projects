#pragma once
#include "Cbor.h"
#include "esp_random.h"
#include <mbedtls/aes.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/platform_util.h>
extern "C" {
#include <mbedtls/constant_time.h>
}

namespace crypto {
template<class T> void wipe(T &v) { mbedtls_platform_zeroize(&v,sizeof v); }
template<size_t N> struct Secret {
  uint8_t b[N] = {};
  ~Secret() { wipe(b); }
};

inline int randomBytes(void *, uint8_t *dst, size_t len) {
  esp_fill_random(dst,len);
  return 0;
}
inline bool hash(const void *p, size_t n, uint8_t *dest) {
  return mbedtls_sha256_ret(static_cast<const uint8_t*>(p),n,dest,0)==0;
}
inline bool matchMac(const uint8_t *key, const uint8_t *data, size_t n, cbor::View tag) {
  Secret<32> mac;
  return tag.bytes(16) &&
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),key,32,data,n,mac.b)==0 &&
    mbedtls_ct_memcmp(mac.b,tag.data,16)==0;
}

// CTAP PIN protocol 1 specifies a zero IV for these transport messages only.
inline bool pinCipher(bool encrypt, const uint8_t *key, const uint8_t *src, size_t n, uint8_t *dst) {
  uint8_t iv[16]={};
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  int rc=encrypt ? mbedtls_aes_setkey_enc(&aes,key,256) : mbedtls_aes_setkey_dec(&aes,key,256);
  if (!rc) rc=mbedtls_aes_crypt_cbc(&aes,encrypt ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT,n,iv,src,dst);
  mbedtls_aes_free(&aes);
  return rc==0;
}

// Persistent records use independent random nonces and authenticated encryption.
template<size_t N> struct Sealed {
  uint8_t iv[12], data[N], tag[16];

  bool seal(const uint8_t *key, uint8_t slot, const uint8_t *src) {
    esp_fill_random(iv,sizeof iv);
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    int rc=mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,key,256);
    if (!rc) rc=mbedtls_gcm_crypt_and_tag(&g,MBEDTLS_GCM_ENCRYPT,N,iv,sizeof iv,&slot,1,src,data,16,tag);
    mbedtls_gcm_free(&g);
    return rc==0;
  }
  bool open(const uint8_t *key, uint8_t slot, uint8_t *dst) const {
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    int rc=mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,key,256);
    if (!rc) rc=mbedtls_gcm_auth_decrypt(&g,N,iv,sizeof iv,&slot,1,tag,16,data,dst);
    mbedtls_gcm_free(&g);
    return rc==0;
  }
};

struct P256 {
  mbedtls_ecdsa_context k;
  P256() {mbedtls_ecdsa_init(&k);}
  ~P256() {mbedtls_ecdsa_free(&k);}
  P256(const P256&)=delete;
  P256& operator=(const P256&)=delete;
  void clear() {mbedtls_ecdsa_free(&k); mbedtls_ecdsa_init(&k);}
  bool generate() {
    clear();
    return mbedtls_ecdsa_genkey(&k,MBEDTLS_ECP_DP_SECP256R1,randomBytes,nullptr)==0;
  }
  bool cose(cbor::Out &w, int alg) const {
    uint8_t x[32],y[32];
    if (mbedtls_mpi_write_binary(&k.Q.X,x,32) || mbedtls_mpi_write_binary(&k.Q.Y,y,32)) return false;
    w.map(5);
    w.num(1); w.num(2);
    w.num(3); w.num(alg);
    w.num(-1); w.num(1);
    w.num(-2); w.bytes(x,32);
    w.num(-3); w.bytes(y,32);
    return w.ok;
  }
  bool shared(cbor::View peer, uint8_t *key) {
    auto x=peer.get(-2), y=peer.get(-3);
    if (!peer.get(1).is(2) || !peer.get(3).is(-25) || !peer.get(-1).is(1) ||
        !x.bytes(32) || !y.bytes(32) || k.grp.id!=MBEDTLS_ECP_DP_SECP256R1) return false;
    mbedtls_ecp_point q;
    mbedtls_mpi z;
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&z);
    Secret<32> raw;
    bool ok=!mbedtls_mpi_read_binary(&q.X,x.data,32) && !mbedtls_mpi_read_binary(&q.Y,y.data,32)
      && !mbedtls_mpi_lset(&q.Z,1) && !mbedtls_ecp_check_pubkey(&k.grp,&q)
      && !mbedtls_ecdh_compute_shared(&k.grp,&z,&q,&k.d,randomBytes,nullptr)
      && !mbedtls_mpi_write_binary(&z,raw.b,32) && hash(raw.b,32,key);
    mbedtls_ecp_point_free(&q);
    mbedtls_mpi_free(&z);
    return ok;
  }
  bool load(const uint8_t *scalar) {
    clear();
    return !mbedtls_ecp_group_load(&k.grp,MBEDTLS_ECP_DP_SECP256R1)
      && !mbedtls_mpi_read_binary(&k.d,scalar,32) && !mbedtls_ecp_check_privkey(&k.grp,&k.d);
  }
  bool sign(const uint8_t *digest, uint8_t *sig, size_t &n) {
    return !mbedtls_ecdsa_write_signature(&k,MBEDTLS_MD_SHA256,digest,32,sig,&n,randomBytes,nullptr);
  }
};

// Boot test uses ephemeral keys, never the credential store.
inline bool selfTest() {
  P256 a,b;
  uint8_t buf[96],sig[MBEDTLS_ECDSA_MAX_LEN],digest[32];
  size_t n=0;
  Secret<32> x,y,z;
  Sealed<32> box;
  cbor::Out w(buf,sizeof buf);
  if (!a.generate() || !b.generate() || !a.cose(w,-25) || !b.shared(cbor::View::read(buf,w.len),x.b)) return false;
  w.len=0;
  if (!b.cose(w,-25) || !a.shared(cbor::View::read(buf,w.len),y.b) || memcmp(x.b,y.b,32)) return false;
  if (!hash("Nano USB test",13,digest) || !a.sign(digest,sig,n) ||
      mbedtls_ecdsa_read_signature(&a.k,digest,32,sig,n)) return false;
  if (!box.seal(x.b,1,digest) || !box.open(y.b,1,z.b) || memcmp(digest,z.b,32)) return false;
  return pinCipher(true,x.b,digest,32,buf) && pinCipher(false,y.b,buf,32,z.b) && !memcmp(digest,z.b,32);
}
}
