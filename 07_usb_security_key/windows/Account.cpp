#include "Nano.h"
#include <lm.h>
#include <sddl.h>

namespace nano {
Binding account(const wchar_t *name){
    require(name && *name && !wcspbrk(name,L"\\/@") && wcslen(name)<=UNLEN,
            L"Use a local account name only, without the machine prefix.");
    Binding b{};
    USER_INFO_23 *local=nullptr;
    require(NetUserGetInfo(nullptr,name,23,(LPBYTE*)&local)==NERR_Success,
            L"Local account not found. In the VM run whoami and use the name after the backslash.");
    LPWSTR str=nullptr;
    bool valid=local->usri23_name && wcslen(local->usri23_name)<=UNLEN &&
        !(local->usri23_flags & UF_ACCOUNTDISABLE) && (local->usri23_flags & UF_NORMAL_ACCOUNT) &&
        ConvertSidToStringSidW(local->usri23_user_sid,&str);
    if(valid && wcslen(str)<_countof(b.sid)) {
        wcscpy_s(b.sid,str); wcscpy_s(b.user,local->usri23_name);
    }
    if(str) LocalFree(str);
    NetApiBufferFree(local);
    require(*b.sid,L"Expected an enabled local user.");
    USER_INFO_24 *identity=nullptr;
    if(NetUserGetInfo(nullptr,b.user,24,(LPBYTE*)&identity)==NERR_Success){
        bool online=identity->usri24_internet_identity;
        NetApiBufferFree(identity);
        require(!online,L"This provider supports local accounts only.");
    }
    return b;
}

Binding readBinding(){
    Binding b{};
    DWORD cb=sizeof b;
    require(RegGetValueW(HKEY_LOCAL_MACHINE,config,L"Binding",RRF_RT_REG_BINARY,nullptr,&b,&cb)==ERROR_SUCCESS
        && cb==sizeof b && b.version==2 && b.sealedSize && b.sealedSize<=sizeof b.sealed &&
        b.sid[_countof(b.sid)-1]==0 &&
        b.user[_countof(b.user)-1]==0,L"No valid enrollment. Run NanoSetup enroll first.");
    Binding current=account(b.user);
    require(wcscmp(current.sid,b.sid)==0,L"Account SID changed. Re-enroll the account.");
    return b;
}
}
