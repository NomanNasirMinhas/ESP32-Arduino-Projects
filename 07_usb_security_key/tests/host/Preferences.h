#pragma once
#include <string>
#include <vector>
#include <map>
struct Preferences {
  std::map<std::string, std::vector<uint8_t>> db;
  bool begin(const char*,bool) {return true;}
  bool clear() {db.clear(); return true;}
  bool isKey(const char *name) {return db.count(name)>0;}
  size_t getBytesLength(const char *name) {return isKey(name) ? db[name].size() : 0;}
  size_t getBytes(const char *name,void *dst,size_t n) {
    if (!isKey(name) || n!=db[name].size()) return 0;
    memcpy(dst,db[name].data(),n);
    return n;
  }
  size_t putBytes(const char *name,const void *src,size_t n) {
    auto p=static_cast<const uint8_t*>(src);
    db[name].assign(p,p+n);
    return n;
  }
  uint32_t getUInt(const char *name,uint32_t fallback) {
    uint32_t v;
    return getBytes(name,&v,4)==4 ? v : fallback;
  }
  size_t putUInt(const char *name,uint32_t v) {return putBytes(name,&v,4);}
};
