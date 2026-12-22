#include "Nano.h"
#include <dpapi.h>
#include <cstddef>

namespace nano {
namespace {
struct LocalBlob {
    DATA_BLOB value{};
    ~LocalBlob(){
        if(value.pbData) {
            SecureZeroMemory(value.pbData,value.cbData);
            LocalFree(value.pbData);
        }
    }
};
// Machine DPAPI works in both elevated setup and LogonUI. The additional
// entropy binds it to this Nano credential, salt, local SID and public key.
void bind(const Binding &b,const UnlockKey &key,Secret<Digest> &entropy) {
    Digest zero{};
    require(b.version==2 && key.value!=zero && b.salt!=zero,L"Missing key-bound enrollment.");
    BCRYPT_ALG_HANDLE alg=nullptr;
    require(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)==0);
    auto rc=BCryptHash(alg,(PUCHAR)key.value.data(),32,(PUCHAR)&b,ULONG(offsetof(Binding,sealedSize)),
                       entropy.value.data(),32);
    BCryptCloseAlgorithmProvider(alg,0);
    require(rc==0,L"Could not bind the Nano to this Windows account.");
}
}

void sealPassword(Binding &b,const UnlockKey &key,const LocalPassword &password) {
    Secret<Digest> entropy;
    bind(b,key,entropy);
    DATA_BLOB extra={32,entropy.value.data()};
    require(*password.value!=0,L"Blank local passwords are not supported.");
    // Fixed-size, zero-padded UTF-16 so the ciphertext length is independent
    // of the account password length.
    DATA_BLOB plain={sizeof(password.value),(BYTE*)password.value};
    LocalBlob cipher;
    require(CryptProtectData(&plain,L"Nano07 local sign-in",&extra,nullptr,nullptr,
              CRYPTPROTECT_UI_FORBIDDEN|CRYPTPROTECT_LOCAL_MACHINE,&cipher.value) &&
              cipher.value.cbData>0 && cipher.value.cbData<=sizeof b.sealed,
              L"Windows could not protect this credential. Enrollment stopped.");
    SecureZeroMemory(b.sealed,sizeof b.sealed);
    b.sealedSize=cipher.value.cbData;
    memcpy(b.sealed,cipher.value.pbData,b.sealedSize);
}

void openPassword(const Binding &b,const UnlockKey &key,LocalPassword &password) {
    password.clear();
    Secret<Digest> entropy;
    bind(b,key,entropy);
    require(b.sealedSize && b.sealedSize<=sizeof b.sealed);
    DATA_BLOB extra={32,entropy.value.data()};
    DATA_BLOB cipher={b.sealedSize,(BYTE*)b.sealed};
    LocalBlob plain;
    require(CryptUnprotectData(&cipher,nullptr,&extra,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.value)
            && plain.value.cbData==sizeof password.value,
            L"Cannot unlock this credential. Use the Windows password tile and re-enroll.");
    auto p=reinterpret_cast<const wchar_t*>(plain.value.pbData);
    require(p[0] && !p[_countof(password.value)-1]);
    memcpy(password.value,p,sizeof password.value);
}
}
