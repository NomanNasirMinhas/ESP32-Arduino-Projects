#include "Nano.h"

// CTAP 2.0 PIN protocol 1, ES256 only. No U2F, silent requests or PIN fallback.
namespace nano {
namespace {
struct Algorithm {
    BCRYPT_ALG_HANDLE h=nullptr;
    explicit Algorithm(PCWSTR name,ULONG flags=0) {
        require(BCryptOpenAlgorithmProvider(&h,name,nullptr,flags)==0,L"CNG algorithm unavailable.");
    }
    ~Algorithm(){BCryptCloseAlgorithmProvider(h,0);}
};
struct Key {
    BCRYPT_KEY_HANDLE h=nullptr;
    ~Key(){if(h) BCryptDestroyKey(h);}
};
struct Shared {
    BCRYPT_SECRET_HANDLE h=nullptr;
    ~Shared(){if(h) BCryptDestroySecret(h);}
};
void sha(const void *in,size_t n,Digest &out,const Digest *macKey=nullptr) {
    Algorithm alg(BCRYPT_SHA256_ALGORITHM,macKey ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0);
    require(BCryptHash(alg.h,macKey ? const_cast<Byte*>(macKey->data()) : nullptr,
      macKey ? 32 : 0,(PUCHAR)in,ULONG(n),out.data(),32)==0,L"CNG SHA-256 failed.");
}
struct Message:Out {
    Byte storage[1024]{};
    Bytes response;
    Message(Byte cmd,unsigned count):Out(storage,sizeof storage){
        put(cmd); if(count) map(count);
    }
    ~Message(){SecureZeroMemory(storage,sizeof storage);}
    View call(Device &dev) {
        require(ok,L"CTAP message too large.");
        response=dev.exchange(storage,len);
        require(!response.empty());
        switch(response[0]){
          case 0: break;
          case 0x28: throw Error{L"Nano storage is full."};
          case 0x2d: case 0x2f: throw Error{L"Button approval timed out or was cancelled."};
          case 0x2e: throw Error{L"Credential missing. Connect the enrolled Nano."};
          case 0x31: throw Error{L"Incorrect Nano PIN. Do not guess repeatedly."};
          case 0x32: throw Error{L"Nano PIN blocked. Use the Windows password tile."};
          case 0x34: throw Error{L"Reconnect the Nano before trying the PIN again."};
          case 0x35: throw Error{L"Set a security key PIN in Windows Settings first."};
          default: throw Error{L"The Nano rejected the request. Reconnect it and retry."};
        }
        View v=View::read(response.data()+1,response.size()-1);
        require(v.type==5);
        return v;
    }
};

struct Point {
    BCRYPT_ECCKEY_BLOB header;
    Byte xy[64];
};
static_assert(sizeof(Point)==72);
Point point(View cose,int alg) {
    auto x=cose.get(-2),y=cose.get(-3);
    require(cose.get(1).is(2) && cose.get(3).is(alg) && cose.get(-1).is(1)
      && x.bytes(32) && y.bytes(32));
    Point p={{ULONG(alg==-25 ? BCRYPT_ECDH_PUBLIC_P256_MAGIC : BCRYPT_ECDSA_PUBLIC_P256_MAGIC),32},{}};
    memcpy(p.xy,x.data,32); memcpy(p.xy+32,y.data,32);
    return p;
}
void import(Algorithm &alg,Point &p,Key &key) {
    require(BCryptImportKeyPair(alg.h,nullptr,BCRYPT_ECCPUBLIC_BLOB,&key.h,(Byte*)&p,sizeof p,0)==0,
            L"Invalid P-256 public key.");
}
void agreement(View peer,Point &ours,Digest &session) {
    Algorithm alg(BCRYPT_ECDH_P256_ALGORITHM);
    Key theirKey,ourKey;
    Point other=point(peer,-25);
    import(alg,other,theirKey);
    ULONG n=0;
    Shared secret;
    Secret<Digest> raw;
    require(BCryptGenerateKeyPair(alg.h,&ourKey.h,256,0)==0 && BCryptFinalizeKeyPair(ourKey.h,0)==0 &&
      BCryptExportKey(ourKey.h,nullptr,BCRYPT_ECCPUBLIC_BLOB,(Byte*)&ours,sizeof ours,&n,0)==0 &&
      n==sizeof ours && BCryptSecretAgreement(ourKey.h,theirKey.h,&secret.h,0)==0 &&
      BCryptDeriveKey(secret.h,BCRYPT_KDF_RAW_SECRET,nullptr,raw.value.data(),32,&n,0)==0 && n==32,
      L"Could not negotiate the key PIN channel.");
    // CNG raw ECDH is little-endian. CTAP hashes the big-endian x coordinate.
    std::reverse(raw.value.begin(),raw.value.end());
    sha(raw.value.data(),32,session);
}
void cipher(bool encrypt,Digest &session,Byte *src,Byte *dst,ULONG n) {
    Algorithm alg(BCRYPT_AES_ALGORITHM);
    Key key;
    Byte iv[16]={}; // zero IV required for CTAP PIN protocol 1
    ULONG written=0;
    require(BCryptSetProperty(alg.h,BCRYPT_CHAINING_MODE,(Byte*)BCRYPT_CHAIN_MODE_CBC,
        sizeof(BCRYPT_CHAIN_MODE_CBC),0)==0 &&
        BCryptGenerateSymmetricKey(alg.h,&key.h,nullptr,0,session.data(),32,0)==0 &&
        (encrypt ? BCryptEncrypt : BCryptDecrypt)(key.h,src,n,nullptr,iv,sizeof iv,dst,n,&written,0)==0 &&
        written==n,L"CTAP PIN channel error.");
}
void sendPoint(Out &req,const Point &ephemeral) {
    req.map(5);
    req.num(1);req.num(2);req.num(3);req.num(-25);req.num(-1);req.num(1);
    req.num(-2);req.bytes(ephemeral.xy,32);req.num(-3);req.bytes(ephemeral.xy+32,32);
}
void pinToken(Device &device,const wchar_t *pin,Digest &token) {
    Secret<Byte[65]> utf8;
    int len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,pin,-1,(char*)utf8.value,65,nullptr,nullptr);
    require(len>=5 && len<=64,L"Enter your Nano PIN (4 to 63 UTF-8 bytes).");
    Secret<Digest> pinHash,session;
    sha(utf8.value,len-1,pinHash.value);
    Message start(6,2);
    start.num(1);start.num(1);start.num(2);start.num(2);
    Point ephemeral{};
    agreement(start.call(device).get(1),ephemeral,session.value);
    Byte encrypted[16];
    cipher(true,session.value,pinHash.value.data(),encrypted,16);
    Message req(6,4);
    req.num(1);req.num(1);req.num(2);req.num(5);
    req.num(3);sendPoint(req,ephemeral);
    req.num(6);req.bytes(encrypted,16);
    auto encryptedToken=req.call(device).get(2);
    require(encryptedToken.bytes(32));
    cipher(false,session.value,const_cast<Byte*>(encryptedToken.data),token.data(),32);
}

struct Request {
    Digest challenge{},user{},rpHash{};
    Secret<Digest> mac;
    char rp[65]{};
    Request(Device &dev,const Binding &b,const wchar_t *pin) {
        // Unique local relying party per account. .invalid cannot host a public site.
        sha(b.sid,wcslen(b.sid)*sizeof(wchar_t),user);
        strcpy_s(rp,"nano07-");
        for(int i=0;i<16;i++) sprintf_s(rp+7+2*i,3,"%02x",unsigned(user[i]));
        strcat_s(rp,".invalid");
        sha(rp,strlen(rp),rpHash);
        require(BCryptGenRandom(nullptr,challenge.data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0);
        Secret<Digest> token;
        pinToken(dev,pin,token.value);
        sha(challenge.data(),32,mac.value,&token.value);
    }
    void validate(View auth,View sig,const Binding &b,bool creation) {
        require(auth.type==2 && (creation ? auth.n>87 : auth.n>37) &&
          !memcmp(auth.data,rpHash.data(),32) && auth.data[32]==(creation ? 0xc5 : 0x85),
          L"Site, PIN verification or user presence check failed.");
        // The Nano returns the canonical DER encoding. CNG expects r || s.
        require(sig.type==2 && sig.n>=8 && sig.n<=72 && sig.data[0]==0x30 && sig.data[1]==sig.n-2);
        Byte raw[64]={};
        unsigned pos=2;
        for (unsigned i=0;i<2;++i) {
            require(pos+2<=sig.n && sig.data[pos]==2);
            unsigned len=sig.data[pos+1]; pos+=2;
            require(len && len<=33 && pos+len<=sig.n && !(sig.data[pos]&128));
            if (len>1 && !sig.data[pos]) {
                require((sig.data[pos+1]&128)!=0);
                ++pos; --len;
            }
            require(len<=32);
            memcpy(raw+(i+1)*32-len,sig.data+pos,len);
            pos+=len;
        }
        require(pos==sig.n);
        Bytes signedData(auth.data,auth.data+auth.n);
        signedData.insert(signedData.end(),challenge.begin(),challenge.end());
        Digest digest;
        sha(signedData.data(),signedData.size(),digest);
        Algorithm alg(BCRYPT_ECDSA_P256_ALGORITHM);
        Key key;
        Point p={{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32},{}};
        memcpy(p.xy,b.publicKey.data(),64);
        import(alg,p,key);
        require(BCryptVerifySignature(key.h,nullptr,digest.data(),32,raw,64,0)==0,
                L"Nano signature verification failed.");
    }
};
}

void identify(Device &dev) {
    Message m(4,0);
    auto info=m.call(dev);
    auto guid=info.get(3),opts=info.get(4);
    require(guid.bytes(16) && !memcmp(guid.data,model,16) && opts.get("rk").yes()
       && opts.get("up").yes(),L"Expected Project 07 firmware on the Nano.");
    require(opts.get("clientPin").yes(),L"Set the key PIN in Windows Security first.");
    auto extensions=info.get(2);
    const Byte *pos=extensions.data;
    bool supported=false;
    if(extensions.type==4) for(unsigned i=0;i<extensions.n;i++)
        if(extensions.take(pos).is("hmac-secret")) supported=true;
    require(supported,L"Update the Nano to Project 07 firmware with hmac-secret before installing.");
}
void enroll(Device &dev,Binding &b,const wchar_t *pin) {
    identify(dev);
    Request ctx(dev,b,pin);
    require(BCryptGenRandom(nullptr,b.salt.data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0);
    Message m(1,8);
    m.num(1); m.bytes(ctx.challenge.data(),32);
    m.num(2); m.map(1); m.text("id"); m.text(ctx.rp);
    m.num(3); m.map(2); m.text("id"); m.bytes(ctx.user.data(),32);
    m.text("name"); m.text("Nano local VM");
    m.num(4); m.array(1); m.map(2); m.text("alg");m.num(-7);
    m.text("type");m.text("public-key");
    m.num(6);m.map(1);m.text("hmac-secret");m.flag(true);
    m.num(7);m.map(1);m.text("rk");m.flag(true);
    m.num(8);m.bytes(ctx.mac.value.data(),16);m.num(9);m.num(1);
    auto att=m.call(dev);
    auto auth=att.get(2),stmt=att.get(3);
    require(att.get(1).is("packed") && stmt.get("alg").is(-7) && auth.type==2 && auth.n>87 &&
       !memcmp(auth.data+37,model,16) && auth.data[53]==0 && auth.data[54]==32);
    const Byte *cursor=auth.data+87,*end=auth.data+auth.n;
    View cose;
    cose.limit=end;
    require(View::parse(cursor,end,cose) && View::read(cursor,end-cursor).get("hmac-secret").yes(),
            L"Key-bound credential creation failed.");
    auto pk=point(cose,-7);
    memcpy(b.publicKey.data(),pk.xy,64);
    memcpy(b.id.data(),auth.data+55,32);
    ctx.validate(auth,stmt.get("sig"),b,true);
}
void verify(Device &dev,const Binding &b,const wchar_t *pin,UnlockKey &key) {
    key.clear();
    identify(dev);
    Request ctx(dev,b,pin);
    Message start(6,2);
    start.num(1);start.num(1);start.num(2);start.num(2);
    Point ephemeral{};
    Secret<Digest> session,tag;
    agreement(start.call(dev).get(1),ephemeral,session.value);
    Digest encryptedSalt{},salt=b.salt;
    cipher(true,session.value,salt.data(),encryptedSalt.data(),32);
    sha(encryptedSalt.data(),32,tag.value,&session.value);
    Message m(2,6);
    m.num(1);m.text(ctx.rp);m.num(2);m.bytes(ctx.challenge.data(),32);
    m.num(3);m.array(1);m.map(2);
    m.text("id");m.bytes(b.id.data(),32);m.text("type");m.text("public-key");
    m.num(4);m.map(1);m.text("hmac-secret");m.map(4);
    m.num(1);sendPoint(m,ephemeral);
    m.num(2);m.bytes(encryptedSalt.data(),32);
    m.num(3);m.bytes(tag.value.data(),16);
    m.num(4);m.num(1);
    m.num(6);m.bytes(ctx.mac.value.data(),16);m.num(7);m.num(1);
    auto a=m.call(dev);
    auto desc=a.get(1),id=desc.get("id"),user=a.get(4).get("id");
    require(desc.get("type").is("public-key") && id.bytes(32) && !memcmp(id.data,b.id.data(),32)
        && user.bytes(32) && !memcmp(user.data,ctx.user.data(),32),L"Wrong enrolled key or local account.");
    auto auth=a.get(2);
    ctx.validate(auth,a.get(3),b,false);
    // Only release the output after verifying all signed assertion data.
    auto wrapped=View::read(auth.data+37,auth.n-37).get("hmac-secret");
    require(wrapped.bytes(32),L"Missing signed hmac-secret output. Re-enroll the Nano.");
    cipher(false,session.value,const_cast<Byte*>(wrapped.data),key.value.data(),32);
}
}
