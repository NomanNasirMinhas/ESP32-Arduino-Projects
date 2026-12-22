#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Definite-length CTAP CBOR. Validate the complete tree once, including map
// ordering, before taking any borrowed views into the receive buffer.
namespace cbor {
struct View {
  const uint8_t *data = nullptr;
  uint32_t n = 0;
  uint8_t type = 255;
  bool exists() const { return data != nullptr; }
  bool is(int i) const {
    return type == (i < 0 ? 1 : 0) && n == uint32_t(i < 0 ? -1-i : i);
  }
  bool is(const char *s) const {
    return type == 3 && n == strlen(s) && !memcmp(data,s,n);
  }
  bool bytes(size_t size) const { return type == 2 && n == size; }
  bool yes() const { return type == 7 && n == 21; }
  bool boolean() const { return type == 7 && (n == 20 || n == 21); }

  static bool parse(const uint8_t *&p, const uint8_t *end, View &v, unsigned depth = 0) {
    if (depth > 8 || p == end) return false;
    const uint8_t h = *p++;
    v.type = h >> 5;
    v.n = h & 31;
    if (v.n >= 24) {
      if (v.n > 26) return false;
      unsigned bytes = 1U << (v.n - 24);
      if (size_t(end - p) < bytes) return false;
      v.n = 0;
      for (unsigned i=0; i<bytes; ++i) v.n = (v.n << 8) | *p++;
      if (v.n < 24 || (bytes >= 2 && v.n <= 255) || (bytes == 4 && v.n <= 65535)) return false;
    }
    v.data = p;
    if (v.type < 2) return true;
    if (v.type == 7) return v.boolean() || v.n == 22;
    if (v.type > 5 || v.n > size_t(end-p)) return false;
    if (v.type < 4) { p += v.n; return true; }
    const uint8_t *last = nullptr;
    size_t lastLen = 0;
    for (uint32_t i=0; i<v.n; ++i) {
      View item;
      if (v.type == 5) {
        const uint8_t *key = p;
        if (!parse(p,end,item,depth+1) || item.type > 3) return false;
        const size_t len = p-key;
        if (last) {
          int cmp = memcmp(last,key,len < lastLen ? len : lastLen);
          if (cmp > 0 || (cmp == 0 && lastLen >= len)) return false;
        }
        last=key; lastLen=len;
      }
      if (!parse(p,end,item,depth+1)) return false;
    }
    return true;
  }

  const uint8_t *limit = nullptr;
  static View read(const uint8_t *p, size_t size) {
    View v;
    v.limit = p+size;
    if (!parse(p,v.limit,v) || p != v.limit) return {};
    return v;
  }
  View take(const uint8_t *&p) const {
    View v;
    v.limit=limit;
    if (!parse(p,limit,v)) return {};
    return v;
  }
  template <class K> View get(K key) const {
    if (type != 5) return {};
    const uint8_t *p=data;
    for (uint32_t i=0;i<n;++i) {
      View k=take(p), v=take(p);
      if (k.is(key)) return v;
    }
    return {};
  }
};

struct Out {
  uint8_t *buf;
  size_t cap, len;
  bool ok;
  Out(uint8_t *b, size_t size) : buf(b), cap(size), len(0), ok(true) {}
  void raw(const void *p, size_t count) {
    if (!ok || count > cap-len) {ok=false; return;}
    if (count) memcpy(buf+len,p,count);
    len+=count;
  }
  void put(uint8_t b) { raw(&b,1); }
  void item(uint8_t base,size_t n) {
    if (n<24) put(base+n);
    else if (n<=255) {put(base+24); put(n);}
    else if (n<=65535) {put(base+25); put(n>>8); put(n);}
    else ok=false;
  }
  void num(int i) { if (i<0) item(0x20,-1-i); else item(0,i); }
  void bytes(const void *p,size_t n) {item(0x40,n); raw(p,n);}
  void text(const char *s) {size_t n=strlen(s); item(0x60,n); raw(s,n);}
  void array(size_t n) {item(0x80,n);}
  void map(size_t n) {item(0xa0,n);}
  void flag(bool b) {put(b ? 0xf5 : 0xf4);}
};
}
