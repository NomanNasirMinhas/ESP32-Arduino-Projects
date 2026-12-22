#include "Nano.h"
#include <credentialprovider.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <ntsecapi.h>
#include <wincred.h>
#include <dpapi.h>
#include <wrl/client.h>
#include <atomic>
#include <new>
#include <cwchar>

namespace nano {
using Microsoft::WRL::ComPtr;
using Scenario=CREDENTIAL_PROVIDER_USAGE_SCENARIO;
using Serialization=CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION;
using Icon=CREDENTIAL_PROVIDER_STATUS_ICON;

static std::atomic<long> objects{0};
struct Lifetime {
    std::atomic<ULONG> refs{1};
    Lifetime(){++objects;}
    ~Lifetime(){--objects;}
};
#define REFS() \
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;} \
    ULONG STDMETHODCALLTYPE Release() override {ULONG n=--refs; if(!n) delete this; return n;}

enum Field:DWORD {Logo,Label,Instructions,Pin,Submit,Fields};
constexpr wchar_t step1[]=L"Enter the Nano PIN and press Enter. Tap the button when it flashes blue.";
struct FieldInfo {CREDENTIAL_PROVIDER_FIELD_TYPE type; PCWSTR text; const GUID *guid;};
const FieldInfo fields[]={
    {CPFT_TILE_IMAGE,title,&CPFG_CREDENTIAL_PROVIDER_LOGO},
    {CPFT_SMALL_TEXT,title,&CPFG_CREDENTIAL_PROVIDER_LABEL},
    {CPFT_SMALL_TEXT,step1,nullptr},
    {CPFT_PASSWORD_TEXT,L"Nano security key PIN",nullptr},
    {CPFT_SUBMIT_BUTTON,L"Continue",nullptr}
};
static_assert(_countof(fields)==Fields);

// A white USB key on teal, drawn locally at the Windows tile size.
HBITMAP logo() {
    BITMAPINFO bi={};
    auto &hdr=bi.bmiHeader;
    hdr.biSize=sizeof hdr;hdr.biWidth=128;hdr.biHeight=-128;
    hdr.biPlanes=1;hdr.biBitCount=32;hdr.biCompression=BI_RGB;
    void *pixels=nullptr;
    auto bmp=CreateDIBSection(nullptr,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bmp) return nullptr;
    auto p=static_cast<DWORD*>(pixels);
    for(int y=0;y<128;y++) for(int x=0;x<128;x++) {
        int dx=x-64,dy=y-79;
        bool plug=abs(dx)<18 && y>13 && y<44 && !(abs(abs(dx)-8)<4 && y<31 && y>19);
        bool body=abs(dx)<29 && y>=44 && y<=79;
        int r=dx*dx+dy*dy;
        *p++=(plug || body || r<29*29) && r>10*10 ? 0xffffffff : 0xff006863;
    }
    return bmp;
}

// Called after fresh key verification and key-bound DPAPI unsealing. Windows
// Negotiate validates the password. This DLL never performs password validation.
void serialize(Scenario scenario,const Binding &b,wchar_t *password,Serialization *out) {
    wchar_t machine[MAX_COMPUTERNAME_LENGTH+1]={};
    DWORD chars=_countof(machine);
    require(GetComputerNameW(machine,&chars)!=FALSE);
    LSA_HANDLE lsa=nullptr;
    require(LsaConnectUntrusted(&lsa)==0,L"Windows authentication is unavailable.");
    char negotiate[]="Negotiate";
    LSA_STRING package={9,10,negotiate};
    ULONG packageId=0;
    auto status=LsaLookupAuthenticationPackage(lsa,&package,&packageId);
    LsaDeregisterLogonProcess(lsa);
    require(status==0,L"Negotiate is unavailable.");

    Secret<wchar_t[2048]> protectedPassword;
    chars=_countof(protectedPassword.value);
    CRED_PROTECTION_TYPE type=CredUnprotected;
    require(CredProtectW(FALSE,password,DWORD(wcslen(password)+1),protectedPassword.value,&chars,&type)!=FALSE &&
      type!=CredUnprotected,L"Windows could not protect the password.");
    DWORD size=DWORD(sizeof(KERB_INTERACTIVE_UNLOCK_LOGON)+
        sizeof(wchar_t)*(wcslen(machine)+wcslen(b.user)+wcslen(protectedPassword.value)));
    auto buffer=static_cast<BYTE*>(CoTaskMemAlloc(size));
    require(buffer!=nullptr,L"Not enough memory.");
    ZeroMemory(buffer,size);
    auto &logon=reinterpret_cast<KERB_INTERACTIVE_UNLOCK_LOGON*>(buffer)->Logon;
    logon.MessageType=scenario==CPUS_UNLOCK_WORKSTATION ? KerbWorkstationUnlockLogon : KerbInteractiveLogon;
    size_t offset=sizeof(KERB_INTERACTIVE_UNLOCK_LOGON);
    auto pack=[&](UNICODE_STRING &dst,PCWSTR value) {
        dst.Length=dst.MaximumLength=USHORT(wcslen(value)*sizeof(wchar_t));
        memcpy(buffer+offset,value,dst.Length);
        dst.Buffer=reinterpret_cast<PWSTR>(offset);
        offset+=dst.Length;
    };
    pack(logon.LogonDomainName,machine);
    pack(logon.UserName,b.user);
    pack(logon.Password,protectedPassword.value);
    out->ulAuthenticationPackage=packageId;
    out->clsidCredentialProvider=providerId;
    out->cbSerialization=size;
    out->rgbSerialization=buffer;
}

class Tile final:public ICredentialProviderCredential2,private Lifetime {
    Binding binding;
    Scenario scenario;
    ComPtr<ICredentialProviderCredentialEvents> events;
    KeyPin pin;
    void clearInput() {
        pin.clear();
        if(events) events->SetFieldString(this,Pin,L"");
    }
public:
    Tile(const Binding &b,Scenario s):binding(b),scenario(s){}
    REFS()
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void **v) override {
        if(!v) return E_POINTER;
        *v=nullptr;
        if(iid!=IID_IUnknown && iid!=__uuidof(ICredentialProviderCredential) &&
           iid!=__uuidof(ICredentialProviderCredential2)) return E_NOINTERFACE;
        *v=static_cast<ICredentialProviderCredential2*>(this);
        AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetUserSid(PWSTR *s) override {return SHStrDupW(binding.sid,s);}
    HRESULT STDMETHODCALLTYPE Advise(ICredentialProviderCredentialEvents *p) override {
        events=p;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnAdvise() override {events.Reset();clearInput();return S_OK;}
    HRESULT STDMETHODCALLTYPE SetSelected(BOOL *autoLogin) override {
        *autoLogin=FALSE;clearInput();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetDeselected() override {clearInput();return S_OK;}
    HRESULT STDMETHODCALLTYPE GetFieldState(DWORD f,CREDENTIAL_PROVIDER_FIELD_STATE *s,
                CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE *interactive) override {
        if(f>=Fields) return E_INVALIDARG;
        DWORD input=Pin;
        *s=(f==Logo || f==Label)?CPFS_DISPLAY_IN_BOTH:CPFS_DISPLAY_IN_SELECTED_TILE;
        *interactive=(f==input)?CPFIS_FOCUSED:CPFIS_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStringValue(DWORD f,PWSTR *out) override {
        if(f>=Fields) return E_INVALIDARG;
        if(f==Pin) return SHStrDupW(L"",out);
        return SHStrDupW(fields[f].text,out);
    }
    HRESULT STDMETHODCALLTYPE SetStringValue(DWORD f,PCWSTR text) override {
        pin.clear();
        if(!text || f!=Pin || wcsnlen_s(text,65)>=65) return E_INVALIDARG;
        wcscpy_s(pin.value,text);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBitmapValue(DWORD f,HBITMAP *bmp) override {
        if(f!=Logo) return E_INVALIDARG;
        *bmp=logo();return *bmp ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetSubmitButtonValue(DWORD f,DWORD *adjacent) override {
        if(f!=Submit) return E_INVALIDARG;
        *adjacent=Pin;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSerialization(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE *result,
              Serialization *out,PWSTR *message,Icon *icon) override {
        if(!result || !out || !message || !icon) return E_POINTER;
        *result=CPGSR_NO_CREDENTIAL_NOT_FINISHED;*out={};*message=nullptr;*icon=CPSI_NONE;
        PCWSTR error=L"Nano sign-in failed. Use the password tile.";
        try {
            auto current=readBinding();
            require(!memcmp(&current,&binding,sizeof binding),L"Enrollment changed. Select the user again.");
            require(*pin.value,L"Enter the Nano PIN.");
            auto usb=openNano();
            UnlockKey output;
            verify(*usb,binding,pin.value,output);
            clearInput();
            LocalPassword password;
            openPassword(binding,output,password);
            output.clear();
            serialize(scenario,binding,password.value,out);
            password.clear();
            *result=CPGSR_RETURN_CREDENTIAL_FINISHED;
            return S_OK;
        } catch(Error e){error=e.why;} catch(...) {}
        clearInput();
        *icon=CPSI_ERROR;
        return SHStrDupW(error,message);
    }
    HRESULT STDMETHODCALLTYPE ReportResult(NTSTATUS status,NTSTATUS,PWSTR *msg,Icon *icon) override {
        *msg=nullptr;*icon=CPSI_NONE;
        clearInput();
        if(status<0) {
            *icon=CPSI_ERROR;
            return SHStrDupW(L"Sign in with the password tile. If your password changed, run NanoSetup refresh.",msg);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCheckboxValue(DWORD,BOOL*,PWSTR*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetComboBoxValueCount(DWORD,DWORD*,DWORD*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetComboBoxValueAt(DWORD,DWORD,PWSTR*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetCheckboxValue(DWORD,BOOL) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetComboBoxSelectedValue(DWORD,DWORD) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE CommandLinkClicked(DWORD) override {return E_NOTIMPL;}
};

class Provider final:public ICredentialProvider,public ICredentialProviderSetUserArray,private Lifetime {
    Scenario scenario=CPUS_INVALID;
    ComPtr<ICredentialProviderUserArray> users;
    ComPtr<Tile> tile;
public:
    REFS()
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void **v) override {
        if(!v) return E_POINTER;
        *v=nullptr;
        if(iid==IID_IUnknown || iid==__uuidof(ICredentialProvider)) *v=static_cast<ICredentialProvider*>(this);
        else if(iid==__uuidof(ICredentialProviderSetUserArray)) *v=static_cast<ICredentialProviderSetUserArray*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetUsageScenario(Scenario s,DWORD) override {
        scenario=CPUS_INVALID;tile.Reset();
        if((s!=CPUS_LOGON && s!=CPUS_UNLOCK_WORKSTATION) || GetSystemMetrics(SM_REMOTESESSION)) return E_NOTIMPL;
        scenario=s;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetUserArray(ICredentialProviderUserArray *arr) override {
        users=arr;tile.Reset();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSerialization(const Serialization*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE Advise(ICredentialProviderEvents*,UINT_PTR) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE UnAdvise() override {tile.Reset();users.Reset();return S_OK;}
    HRESULT STDMETHODCALLTYPE GetFieldDescriptorCount(DWORD *n) override {*n=Fields;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetFieldDescriptorAt(DWORD i,CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR **out) override {
        *out=nullptr;
        if(i>=Fields) return E_INVALIDARG;
        auto fd=static_cast<CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR*>(CoTaskMemAlloc(sizeof(CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR)));
        if(!fd) return E_OUTOFMEMORY;
        *fd={i,fields[i].type,nullptr,fields[i].guid ? *fields[i].guid : GUID_NULL};
        auto hr=SHStrDupW(fields[i].text,&fd->pszLabel);
        if(FAILED(hr)){CoTaskMemFree(fd);return hr;}
        *out=fd;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCredentialCount(DWORD *n,DWORD *selected,BOOL *automatic) override {
        *n=0;*selected=CREDENTIAL_PROVIDER_NO_DEFAULT;*automatic=FALSE;
        if(scenario==CPUS_INVALID || !users) return S_OK;
        try {
            if(!tile) {
                auto b=readBinding();
                DWORD count=0;
                if(FAILED(users->GetCount(&count))) return S_OK;
                for(DWORD i=0;i<count;i++) {
                    ComPtr<ICredentialProviderUser> u;
                    PWSTR sid=nullptr;
                    if(FAILED(users->GetAt(i,&u)) || !u || FAILED(u->GetSid(&sid)) || !sid) continue;
                    bool match=wcscmp(b.sid,sid)==0;
                    CoTaskMemFree(sid);
                    if(match) {tile.Attach(new Tile(b,scenario));break;}
                }
            }
            if(tile) *n=1;
        } catch(...) {tile.Reset();}
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCredentialAt(DWORD i,ICredentialProviderCredential **out) override {
        *out=nullptr;
        return i==0 && tile ? tile.CopyTo(out) : E_INVALIDARG;
    }
};

class Factory final:public IClassFactory,private Lifetime {
public:
    REFS()
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void **v) override {
        *v=nullptr;
        if(iid!=IID_IUnknown && iid!=IID_IClassFactory) return E_NOINTERFACE;
        *v=static_cast<IClassFactory*>(this);AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer,REFIID iid,void **out) override {
        *out=nullptr;
        if(outer) return CLASS_E_NOAGGREGATION;
        auto p=new(std::nothrow) Provider();
        if(!p) return E_OUTOFMEMORY;
        HRESULT hr=p->QueryInterface(iid,out);p->Release();return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL locked) override {objects+=locked ? 1 : -1;return S_OK;}
};
}
STDAPI DllCanUnloadNow() {
    return nano::objects==0 ? S_OK : S_FALSE;
}
STDAPI DllGetClassObject(REFCLSID id,REFIID iid,void **out) {
    if(!out) return E_POINTER;
    *out=nullptr;
    if(id!=nano::providerId) return CLASS_E_CLASSNOTAVAILABLE;
    auto p=new(std::nothrow) nano::Factory();
    if(!p) return E_OUTOFMEMORY;
    HRESULT hr=p->QueryInterface(iid,out); p->Release();return hr;
}
