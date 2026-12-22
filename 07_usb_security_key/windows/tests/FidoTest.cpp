// Desktop integration only. Connect stdin/stdout to the in-memory CTAP fixture.
#include "../Nano.h"
#include <iostream>
using namespace nano;
struct Pipe final:Device {
    Bytes saved;
    bool replay=false;
    Bytes exchange(const Byte *req,size_t n) override {
        if(replay && *req==2) return saved;
        for(size_t i=0;i<n;i++) printf("%02x",unsigned(req[i]));
        puts(""); fflush(stdout);
        std::string s;
        require(bool(std::getline(std::cin,s)) && s.size()%2==0);
        Bytes out;
        for(size_t i=0;i<s.size();i+=2) out.push_back(Byte(std::stoi(s.substr(i,2),nullptr,16)));
        if(*req==2) saved=out;
        return out;
    }
};
int main(){
    try {
        Pipe d;
        Binding b{};
        wcscpy_s(b.sid,L"S-1-5-21-111-222-333-1001");
        constexpr auto fake=L"Simulated-07";
        enroll(d,b,fake);
        UnlockKey output;
        verify(d,b,fake,output);
        LocalPassword password,opened;
        wcscpy_s(password.value,L"Only synthetic data");
        sealPassword(b,output,password);
        output.clear();
        verify(d,b,fake,output);
        openPassword(b,output,opened);
        require(!wcscmp(password.value,opened.value));
        output.value[5]^=1;
        try {openPassword(b,output,opened); return 5;} catch(Error){}
        require(!opened.value[0]);
        output.value[5]^=1;
        b.salt[0]^=1;
        try {openPassword(b,output,opened); return 6;} catch(Error){}
        b.salt[0]^=1;
        b.sealed[b.sealedSize-1]^=1;
        try {openPassword(b,output,opened); return 7;} catch(Error){}
        b.sealed[b.sealedSize-1]^=1;
        fwprintf(stderr,L"PASS signed hmac-secret unlock, DPAPI roundtrip, wrong key, altered salt and ciphertext rejection\n");
        d.replay=true;
        try {verify(d,b,fake,output); return 2;} catch(Error){}
        d.replay=false;
        b.id[2]^=1;
        try {verify(d,b,fake,output); return 3;} catch(Error){}
        b.id[2]^=1;
        b.publicKey[0]^=1;
        try {verify(d,b,fake,output); return 4;} catch(Error){}
        fwprintf(stderr,L"PASS CTAP enrollment, assertion, replay rejection, wrong ID and wrong public key\n");
        return 0;
    } catch(Error e){fwprintf(stderr,L"FAIL %ls\n",e.why);return 1;}
}
