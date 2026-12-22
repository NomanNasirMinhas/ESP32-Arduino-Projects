#include "Nano.h"
#include <shlobj.h>
#include <credentialprovider.h>
#include <sddl.h>
#include <cstdio>
#include <cwchar>

namespace nano {
using std::wstring;
namespace {
wstring com,provider,folder,dll;
void paths() {
    wchar_t guid[40]={};
    require(StringFromGUID2(providerId,guid,_countof(guid))>0);
    com=wstring(L"SOFTWARE\\Classes\\CLSID\\")+guid;
    provider=wstring(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\")+guid;
    PWSTR root=nullptr;
    require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles,0,nullptr,&root)));
    folder=wstring(root)+L"\\Nano07Lab";
    CoTaskMemFree(root);
    dll=folder+L"\\NanoProvider.dll";
}
bool exists(const wstring &path) {
    HKEY key;
    LONG rc=RegOpenKeyExW(HKEY_LOCAL_MACHINE,path.c_str(),0,KEY_READ,&key);
    if(rc==ERROR_SUCCESS) {RegCloseKey(key);return true;}
    require(rc==ERROR_FILE_NOT_FOUND || rc==ERROR_PATH_NOT_FOUND,L"Registry access denied.");
    return false;
}
void writeValue(const wstring &path,PCWSTR name,DWORD type,const void *data,DWORD size) {
    require(RegSetKeyValueW(HKEY_LOCAL_MACHINE,path.c_str(),name,type,data,size)==ERROR_SUCCESS,
            L"Could not write the lab registry key.");
}
void text(const wstring &path,PCWSTR name,PCWSTR value) {
    writeValue(path,name,REG_SZ,value,DWORD((wcslen(value)+1)*sizeof(wchar_t)));
}
bool erase(const wstring &path) {
    auto rc=RegDeleteTreeW(HKEY_LOCAL_MACHINE,path.c_str());
    return rc==ERROR_SUCCESS || rc==ERROR_FILE_NOT_FOUND || rc==ERROR_PATH_NOT_FOUND;
}
bool unregisterOnly() {
    bool ok=erase(provider);
    if(!erase(com)) ok=false;
    if(!erase(config)) ok=false;
    return ok;
}
void validateRegistration() {
    require(exists(provider) && exists(com),L"Missing provider registration. Use the password tile.");
    wchar_t value[1024]={};
    DWORD n=sizeof value;
    require(RegGetValueW(HKEY_LOCAL_MACHINE,(com+L"\\InprocServer32").c_str(),nullptr,
        RRF_RT_REG_SZ,nullptr,value,&n)==ERROR_SUCCESS && dll==value,
        L"Unexpected provider DLL path. Do not use the tile.");
    require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),L"COM initialization failed.");
    ICredentialProvider *test=nullptr;
    HRESULT hr=CoCreateInstance(providerId,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&test));
    if(SUCCEEDED(hr)) {
        hr=test->SetUsageScenario(CPUS_LOGON,0);
        test->Release();
    }
    CoUninitialize();
    require(SUCCEEDED(hr),L"Provider activation failed. Use the VM console and built-in password tile.");
    wprintf(L"PASS: provider registration and COM activation.\n");
}
void removeFiles() {
    DWORD attr=GetFileAttributesW(folder.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES) return;
    require((attr & FILE_ATTRIBUTE_DIRECTORY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT),
            L"Unexpected program directory. No file removed.");
    if(!DeleteFileW(dll.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND)
        throw Error{L"Registration removed. DLL still in use. Restart the guest and run remove again."};
    if(!RemoveDirectoryW(folder.c_str()))
        wprintf(L"Program folder left in place. Check its contents before reinstalling.\n");
}

void deploy(const Binding &b) {
    HRSRC resource=FindResourceW(nullptr,MAKEINTRESOURCEW(101),RT_RCDATA);
    require(resource!=nullptr,L"Missing embedded provider.");
    const void *image=LockResource(LoadResource(nullptr,resource));
    DWORD size=SizeofResource(nullptr,resource);
    require(image && size>1024);
    // Use a new directory. Do not trust a pre-existing directory or junction.
    PSECURITY_DESCRIPTOR sd=nullptr;
    require(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)",SDDL_REVISION_1,&sd,nullptr)!=FALSE);
    SECURITY_ATTRIBUTES sa={sizeof sa,sd,FALSE};
    BOOL created=CreateDirectoryW(folder.c_str(),&sa);
    LocalFree(sd);
    require(created!=FALSE,L"Could not create a fresh Nano07Lab folder under Program Files.");
    try {
        HANDLE file=CreateFileW(dll.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(file!=INVALID_HANDLE_VALUE,L"Could not write provider DLL.");
        DWORD written=0;
        BOOL ok=WriteFile(file,image,size,&written,nullptr);
        CloseHandle(file);
        require(ok && written==size,L"Provider DLL write failed.");
        // Machine DPAPI needs a private ACL in addition to the hardware secret.
        PSECURITY_DESCRIPTOR keyAcl=nullptr;
        require(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;KA;;;SY)(A;;KA;;;BA)",SDDL_REVISION_1,&keyAcl,nullptr)!=FALSE);
        SECURITY_ATTRIBUTES attributes={sizeof attributes,keyAcl,FALSE};
        HKEY h=nullptr;
        DWORD disposition=0;
        LONG rc=RegCreateKeyExW(HKEY_LOCAL_MACHINE,config,0,nullptr,REG_OPTION_NON_VOLATILE,
             KEY_SET_VALUE,&attributes,&h,&disposition);
        LocalFree(keyAcl);
        if(h) RegCloseKey(h);
        require(rc==ERROR_SUCCESS && disposition==REG_CREATED_NEW_KEY,L"Could not create private enrollment storage.");
        writeValue(config,L"Binding",REG_BINARY,&b,sizeof b);
        text(com,nullptr,title);
        text(com+L"\\InprocServer32",nullptr,dll.c_str());
        text(com+L"\\InprocServer32",L"ThreadingModel",L"Apartment");
        // The provider is visible only after all dependencies have been installed.
        text(provider,nullptr,title);
    } catch(...) {
        if(!unregisterOnly()) wprintf(L"Rollback incomplete. Run NanoSetup remove.\n");
        removeFiles();
        throw;
    }
}

template<size_t N> void readHidden(Secret<wchar_t[N]> &inputValue,PCWSTR prompt) {
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode=0,n=0;
    require(GetConsoleMode(input,&mode)!=FALSE,L"A local interactive console is required.");
    wprintf(L"%ls",prompt); fflush(stdout);
    require(SetConsoleMode(input,(mode|ENABLE_LINE_INPUT)&~ENABLE_ECHO_INPUT)!=FALSE);
    Secret<wchar_t[N+2]> line;
    BOOL ok=ReadConsoleW(input,line.value,DWORD(N+1),&n,nullptr);
    SetConsoleMode(input,mode);
    wprintf(L"\n");
    require(ok && n>0 && wcspbrk(line.value,L"\r\n"),L"Entry cancelled or too long.");
    size_t length=wcscspn(line.value,L"\r\n");
    require(length>0 && length<N,L"Entry empty or too long.");
    memcpy(inputValue.value,line.value,length*sizeof(wchar_t));
}
void protectAccount(Binding &b,const UnlockKey &output) {
    LocalPassword password;
    wprintf(L"One-time setup for .\\%ls. Windows will validate the password once.\n",b.user);
    readHidden(password,L"Current Windows account password (hidden)> ");
    HANDLE token=nullptr;
    require(LogonUserW(b.user,L".",password.value,LOGON32_LOGON_INTERACTIVE,
        LOGON32_PROVIDER_DEFAULT,&token)!=FALSE,L"Windows could not validate this account. No password saved.");
    PSID expected=nullptr;
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]={};
    DWORD size=0;
    bool same=GetTokenInformation(token,TokenUser,user,sizeof user,&size) &&
        ConvertStringSidToSidW(b.sid,&expected) && EqualSid(expected,reinterpret_cast<TOKEN_USER*>(user)->User.Sid);
    if(expected) LocalFree(expected);
    CloseHandle(token);
    require(same,L"Windows account identity mismatch.");
    sealPassword(b,output,password);
    LocalPassword check;
    openPassword(b,output,check);
    require(!memcmp(check.value,password.value,sizeof password.value),L"Key-bound storage check failed.");
}
void live(Binding &b,bool first,bool refresh=false) {
    auto key=openNano();
    identify(*key);
    KeyPin pin;
    readHidden(pin,L"Nano security key PIN (hidden)> ");
    if(first) {
        wprintf(L"Registering. Press and release the button when it flashes blue.\n"); fflush(stdout);
        enroll(*key,b,pin.value);
        wprintf(L"Registration verified. Release the button fully.\n");
    }
    wprintf(L"New challenge. Tap and release when blue flashes.\n"); fflush(stdout);
    UnlockKey output;
    verify(*key,b,pin.value,output);
    pin.clear();
    if(first || refresh) protectAccount(b,output);
    else {
        LocalPassword checked;
        openPassword(b,output,checked);
    }
    wprintf(L"PASS: enrolled key signature, account binding, PIN, touch and key-bound storage.\n");
}
void install(PCWSTR name) {
    require(!exists(config) && !exists(com) && !exists(provider)
      && GetFileAttributesW(folder.c_str())==INVALID_FILE_ATTRIBUTES,
      L"Existing setup detected. Run check, or remove the old setup before reinstalling.");
    Binding b=account(name);
    wprintf(L"\nVM lab only. Local account: %ls\nSID: %ls\n"
            L"Take a VM snapshot and confirm password sign-in works before proceeding.\n"
            L"Adds an optional local sign-in tile. No built-in sign-in methods are disabled.\n"
            L"Creates or replaces this account's key and saves a key-encrypted Windows password in this VM.\n"
            L"Type INSTALL to enroll, test, and install> ",b.user,b.sid);
    fflush(stdout);
    wchar_t answer[32]={};DWORD n=0;
    require(ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE),answer,31,&n,nullptr)!=FALSE);
    answer[wcscspn(answer,L"\r\n")]=0;
    require(!wcscmp(answer,L"INSTALL"),L"Cancelled before enrollment.");
    live(b,true);
    deploy(b);
    wprintf(L"Installed. Run NanoSetup.exe check, then lock the VM and choose Sign-in options > Nano ESP32 Lab.\n");
}
}
}

int wmain(int argc,wchar_t **argv) {
    using namespace nano;
    if(argc<2 || !wcscmp(argv[1],L"help")) {
        wprintf(L"Nano ESP32 Lab | Windows 11 x64 guest only\n"
                L"Run as administrator inside the VM.\n"
                L"  NanoSetup.exe probe                  Check key-bound firmware and PIN\n"
                L"  NanoSetup.exe install LocalName      Enroll, verify and add the tile\n"
                L"  NanoSetup.exe check                  Test an enrolled key without logon\n"
                L"  NanoSetup.exe refresh                Re-seal after a Windows password change\n"
                L"  NanoSetup.exe remove                 Unregister and remove the provider\n");
        return 0;
    }
    try {
        require(IsUserAnAdmin()!=FALSE,L"Open Terminal as administrator in the VM.");
        paths();
        if(argc==2 && !_wcsicmp(argv[1],L"probe")) {
            auto key=openNano();identify(*key);
            wprintf(L"Project 07 Nano found. hmac-secret ready and key PIN configured.\n");
        } else if(argc==3 && !_wcsicmp(argv[1],L"install")) install(argv[2]);
        else if(argc==2 && !_wcsicmp(argv[1],L"check")) {
            auto b=readBinding();
            validateRegistration();
            wprintf(L"Verifying the key for local account %ls.\n",b.user);
            live(b,false);
        } else if(argc==2 && !_wcsicmp(argv[1],L"refresh")) {
            auto b=readBinding();
            validateRegistration();
            wprintf(L"Replace the encrypted Windows password for .\\%ls.\n",b.user);
            live(b,false,true);
            writeValue(config,L"Binding",REG_BINARY,&b,sizeof b);
            wprintf(L"Updated the protected credential. Run NanoSetup.exe check.\n");
        } else if(argc==2 && !_wcsicmp(argv[1],L"remove")) {
            require(unregisterOnly(),L"Could not remove all Nano registry entries. Run remove as administrator.");
            removeFiles();
            wprintf(L"Provider removed. The key's own PIN and credentials were left intact.\n");
        } else throw Error{L"Invalid arguments. Run NanoSetup.exe help."};
        return 0;
    } catch(Error e){fwprintf(stderr,L"%ls\n",e.why);}
      catch(...){fwprintf(stderr,L"Unexpected setup failure. Keep using password sign-in.\n");}
    return 1;
}
