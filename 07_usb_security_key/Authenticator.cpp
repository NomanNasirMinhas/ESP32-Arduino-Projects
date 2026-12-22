#include "Vault.h"

namespace key {
namespace {
// Project-specific model identifier. No vendor certificate or borrowed identity.
constexpr uint8_t AAGUID[16]={0x39,0x7a,0x21,0xea,0x2c,0x36,0x4b,0x53,0x8f,0xc2,0xab,0x96,0x72,0x8e,0xb7,0x09};
Vault vault;

struct Pending {
  uint32_t cid,when;
  uint8_t hash[32],slots[SLOTS],count,index;
  // Preserve the encrypted extension input across getNextAssertion.
  uint8_t extension[256];
  size_t extensionLen;
} pending={};

void info(Out &w) {
  w.map(6);
  w.num(1); w.array(1); w.text("FIDO_2_0");
  w.num(2); w.array(1); w.text("hmac-secret");
  w.num(3); w.bytes(AAGUID,16);
  w.num(4); w.map(4);
  w.text("rk"); w.flag(true);
  w.text("up"); w.flag(true);
  w.text("plat"); w.flag(false);
  w.text("clientPin"); w.flag(vault.hasPin());
  w.num(5); w.num(MAX_MSG);
  w.num(6); w.array(1); w.num(1);
}

bool supportsES256(View algorithms) {
  if (algorithms.type!=4) return false;
  const uint8_t *p=algorithms.data;
  for (uint32_t i=0;i<algorithms.n;++i) {
    auto a=algorithms.take(p);
    if (a.get("type").is("public-key") && a.get("alg").is(-7)) return true;
  }
  return false;
}

bool listed(View list,const uint8_t *id) {
  if (list.type!=4) return false;
  const uint8_t *p=list.data;
  for (uint32_t i=0;i<list.n;++i) {
    auto d=list.take(p), candidate=d.get("id");
    if (d.get("type").is("public-key") && candidate.bytes(32) && !memcmp(candidate.data,id,32)) return true;
  }
  return false;
}

void authHeader(Out &w,const uint8_t *rp,bool attested,uint32_t counter,bool ext) {
  w.raw(rp,32);
  w.put((attested ? 0x45 : 0x05) | (ext ? 0x80 : 0)); // ED, AT, UV, UP
  w.put(counter>>24); w.put(counter>>16); w.put(counter>>8); w.put(counter);
}

bool signData(P256 &k,Out &auth,const uint8_t *client,uint8_t *sig,size_t &size) {
  uint8_t digest[32];
  size_t keep=auth.len;
  auth.raw(client,32);
  bool ok=auth.ok && hash(auth.buf,auth.len,digest) && k.sign(digest,sig,size);
  auth.len=keep;
  return ok;
}

Error makeCredential(View req,Out &w) {
  auto client=req.get(1),rp=req.get(2).get("id"),user=req.get(3).get("id");
  auto exclude=req.get(5),opts=req.get(7),rk=opts.get("rk");
  auto enable=req.get(6).get("hmac-secret");
  if (enable.exists() && !enable.boolean()) return INVALID_PARAMETER;
  if (!client.bytes(32) || rp.type!=3 || !rp.n || rp.n>253 || user.type!=2 || !user.n || user.n>64) return INVALID_PARAMETER;
  if (exclude.exists() && exclude.type!=4) return INVALID_CBOR;
  if ((opts.exists() && opts.type!=5) || (rk.exists() && !rk.boolean())) return INVALID_OPTION;
  if (opts.get("up").exists()) return INVALID_OPTION;
  if (!supportsES256(req.get(4))) return UNSUPPORTED_ALG;
  Error result=vault.authorize(req.get(8),req.get(9),client);
  if (result!=OK) return result;
  Record r={};
  if (!hash(rp.data,rp.n,r.rp)) return OTHER;
  r.resident=rk.yes();
  r.userLen=user.n;
  memcpy(r.user,user.data,user.n);
  auto name=req.get(3).get("name");
  if (name.type==3 && name.n<=64 && !memchr(name.data,0,name.n)) memcpy(r.name,name.data,name.n);

  int freeSlot=-1,reuse=-1;
  bool duplicate=false;
  for (int i=0;i<SLOTS;++i) {
    Record old={};
    int state=vault.read(i,old);
    if (state<0) return OTHER;
    if (!state) {if (freeSlot<0) freeSlot=i; continue;}
    if (memcmp(r.rp,old.rp,32)) continue;
    if (listed(exclude,old.id)) duplicate=true;
    if (r.resident && old.resident && old.userLen==user.n && !memcmp(r.user,old.user,user.n)) reuse=i;
  }
  int slot=reuse>=0 ? reuse : freeSlot;
  result=touch();
  if (result!=OK) return result;
  if (duplicate) return EXCLUDED;
  if (slot<0) return FULL;
  P256 k;
  if (!k.generate() || mbedtls_mpi_write_binary(&k.k.d,r.scalar,32)) return OTHER;
  esp_fill_random(r.id,sizeof r.id);
  uint8_t buf[240],sig[MBEDTLS_ECDSA_MAX_LEN];
  size_t size=0;
  Out auth(buf,sizeof buf);
  authHeader(auth,r.rp,true,0,enable.yes());
  auth.raw(AAGUID,16); auth.put(0); auth.put(32); auth.raw(r.id,32);
  if (!k.cose(auth,-7)) return OTHER;
  if (enable.yes()) {
    esp_fill_random(r.credRandom,sizeof r.credRandom);
    auth.map(1); auth.text("hmac-secret"); auth.flag(true);
  }
  if (!signData(k,auth,client.data,sig,size)) return OTHER;
  if (cancelled()) return CANCEL;
  if (!vault.write(slot,r)) return OTHER;

  w.map(3);
  w.num(1); w.text("packed"); // self-attestation with the new key
  w.num(2); w.bytes(buf,auth.len);
  w.num(3); w.map(2); w.text("alg"); w.num(-7); w.text("sig"); w.bytes(sig,size);
  return OK;
}

Error assertion(uint32_t cid,Out &w) {
  if (pending.index>=pending.count || pending.cid!=cid ||
      uint32_t(millis()-pending.when)>=30000) return NOT_ALLOWED;
  Record r={};
  if (vault.read(pending.slots[pending.index],r)!=1) return OTHER;
  uint32_t counter;
  if (!vault.counter(counter)) return OTHER;
  uint8_t buf[176],sig[MBEDTLS_ECDSA_MAX_LEN];
  Out auth(buf,sizeof buf);
  const uint8_t empty[32]={};
  bool extension=pending.extensionLen && memcmp(r.credRandom,empty,32);
  authHeader(auth,r.rp,false,counter,extension);
  if (extension) {
    auto params=View::read(pending.extension,pending.extensionLen);
    auto result=vault.hmacOutput(r,params,auth);
    if (result!=OK) return result;
  }
  size_t size=0;
  P256 k;
  if (!k.load(r.scalar) || !signData(k,auth,pending.hash,sig,size)) return OTHER;
  if (cancelled()) return CANCEL;
  bool many=pending.count>1;
  bool first=many && pending.index==0;
  w.map(3+int(r.resident)+int(first));
  w.num(1); w.map(2); w.text("id"); w.bytes(r.id,32); w.text("type"); w.text("public-key");
  w.num(2); w.bytes(buf,auth.len);
  w.num(3); w.bytes(sig,size);
  if (r.resident) {
    bool withName=many && r.name[0];
    w.num(4); w.map(withName ? 2 : 1); w.text("id"); w.bytes(r.user,r.userLen);
    if (withName) {w.text("name"); w.text(r.name);}
  }
  if (first) {w.num(5); w.num(pending.count);}
  ++pending.index;
  pending.when=millis();
  return OK;
}

Error getAssertion(uint32_t cid,View req,Out &w) {
  auto rp=req.get(1),client=req.get(2),allow=req.get(3),opts=req.get(5),up=opts.get("up");
  if (rp.type!=3 || !rp.n || rp.n>253 || !client.bytes(32)) return INVALID_PARAMETER;
  if (allow.exists() && allow.type!=4) return INVALID_CBOR;
  if (opts.exists() && opts.type!=5) return INVALID_CBOR;
  if (up.exists() && !up.yes()) return UNSUPPORTED_OPTION; // no silent signatures
  auto ext=req.get(4).get("hmac-secret");
  if (ext.exists()) {
    if (ext.type!=5 || (ext.n!=3 && ext.n!=4)) return INVALID_PARAMETER;
    // A validated map of three or four entries has a one-byte CBOR header.
    const uint8_t *start=ext.data-1,*end=start;
    View copy;
    if (!View::parse(end,ext.limit,copy) || size_t(end-start)>sizeof pending.extension) return INVALID_PARAMETER;
    pending.extensionLen=end-start;
    memcpy(pending.extension,start,pending.extensionLen);
  }
  auto result=vault.authorize(req.get(6),req.get(7),client);
  if (result!=OK) return result;
  uint8_t rpHash[32];
  if (!hash(rp.data,rp.n,rpHash)) return OTHER;
  const bool explicitIds=allow.type==4 && allow.n;
  for (int i=0;i<SLOTS;++i) {
    Record r={};
    int state=vault.read(i,r);
    if (state<0) return OTHER;
    if (!state || memcmp(r.rp,rpHash,32)) continue;
    if (explicitIds ? listed(allow,r.id) : r.resident!=0) {
      pending.slots[pending.count++]=i;
      if (explicitIds) break;
    }
  }
  if (!pending.count) return NO_CREDENTIAL;
  result=touch();
  if (result!=OK) return result;
  pending.cid=cid;
  pending.when=millis();
  memcpy(pending.hash,client.data,32);
  return assertion(cid,w);
}

Error execute(uint32_t channel,const uint8_t *req,size_t n,Out &w) {
  if (!n) return INVALID_LENGTH;
  if (req[0]!=8) pending={};
  switch (req[0]) {
    case 4: if (n!=1) return INVALID_LENGTH; info(w); return OK;
    case 7: return n==1 ? vault.reset() : INVALID_LENGTH;
    case 8: return n==1 ? assertion(channel,w) : INVALID_LENGTH;
    case 0x0b: return n==1 ? touch() : INVALID_LENGTH;
    case 1: case 2: case 6: break;
    default: return INVALID_COMMAND;
  }
  View args=View::read(req+1,n-1);
  if (args.type!=5) return INVALID_CBOR;
  if (req[0]==6) return vault.pin(args,w);
  if (req[0]==1) return makeCredential(args,w);
  return getAssertion(channel,args,w);
}
} // namespace

bool begin() { return crypto::selfTest() && vault.begin(); }
void expire() { vault.expire(); }
size_t transact(uint32_t channel,const uint8_t *request,size_t n,uint8_t *response) {
  Out w(response+1,MAX_MSG-1);
  Error status=execute(channel,request,n,w);
  if (!w.ok) status=OTHER;
  if (cancelled()) status=CANCEL;
  if (status!=OK) pending={};
  response[0]=status;
  return status==OK ? 1+w.len : 1;
}
} // namespace key
