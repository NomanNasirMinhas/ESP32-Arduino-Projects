// Run entirely in-process using synthetic strings, without registration or logon.
#include "../Provider.cpp"
#include <cstdio>
#include <cassert>

namespace nano {
static bool approved=false;
Binding fixture{};
Binding readBinding(){return fixture;}
void initFixture(){
    Binding &b=fixture;
    wcscpy_s(b.sid,L"S-1-5-21-123-456-789-1001");
    wcscpy_s(b.user,L"NanoSynthetic");
    b.salt.fill(8);
    UnlockKey secret;secret.value.fill(7);
    LocalPassword pw;wcscpy_s(pw.value,L"FakePassword");
    sealPassword(b,secret,pw);
}
struct FakeDevice:Device {
    Bytes exchange(const Byte*,size_t) override {throw Error{L"No physical traffic in this test"};}
};
std::unique_ptr<Device> openNano(){return std::make_unique<FakeDevice>();}
void verify(Device&,const Binding&,const wchar_t *pin,UnlockKey &secret) {
    require(approved && wcscmp(pin,L"FakePIN")==0,L"No test approval");
    secret.value.fill(7);
}
using Cred=ICredentialProviderCredential;
struct Events final:ICredentialProviderCredentialEvents {
    ULONG count=1;
    DWORD adjacent=0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void**) override {return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override {return ++count;}
    ULONG STDMETHODCALLTYPE Release() override {return --count;}
    HRESULT STDMETHODCALLTYPE SetFieldState(Cred*,DWORD,CREDENTIAL_PROVIDER_FIELD_STATE) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE SetFieldInteractiveState(Cred*,DWORD,CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE SetFieldString(Cred*,DWORD,PCWSTR) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE SetFieldCheckbox(Cred*,DWORD,BOOL,PCWSTR) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetFieldBitmap(Cred*,DWORD,HBITMAP) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetFieldComboBoxSelectedItem(Cred*,DWORD,DWORD) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE DeleteFieldComboBoxItem(Cred*,DWORD,DWORD) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE AppendFieldComboBoxItem(Cred*,DWORD,PCWSTR) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetFieldSubmitButton(Cred*,DWORD,DWORD next) override {adjacent=next;return S_OK;}
    HRESULT STDMETHODCALLTYPE OnCreatingWindow(HWND*) override {return E_NOTIMPL;}
};

void testTile(Scenario use){
    Events events;
    Tile tile(readBinding(),use);
    BOOL autoLog=TRUE;
    assert(SUCCEEDED(tile.Advise(&events)));
    tile.SetSelected(&autoLog);
    assert(!autoLog && Fields==5);
    assert(FAILED(tile.SetStringValue(Submit,L"FakePassword")));
    CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE result;
    Serialization serial{};PWSTR msg=nullptr;Icon icon;
    auto submit=[&](){
        HRESULT hr=tile.GetSerialization(&result,&serial,&msg,&icon);
        if(msg){wprintf(L"  Test status: %ls\n",msg);CoTaskMemFree(msg);msg=nullptr;}
        assert(SUCCEEDED(hr));
    };
    approved=false;
    tile.SetStringValue(Pin,L"FakePIN");submit();
    assert(result==CPGSR_NO_CREDENTIAL_NOT_FINISHED && !serial.rgbSerialization);
    approved=true;
    tile.SetStringValue(Pin,L"FakePIN");
    tile.SetDeselected();
    submit();
    assert(result==CPGSR_NO_CREDENTIAL_NOT_FINISHED && !serial.rgbSerialization);
    tile.SetSelected(&autoLog);
    tile.SetStringValue(Pin,L"FakePIN");submit();
    assert(result==CPGSR_RETURN_CREDENTIAL_FINISHED && serial.rgbSerialization);
    auto logon=reinterpret_cast<KERB_INTERACTIVE_UNLOCK_LOGON*>(serial.rgbSerialization);
    auto check=[&](const UNICODE_STRING &part) {
        auto offset=reinterpret_cast<size_t>(part.Buffer);
        assert(offset>=sizeof(*logon) && offset+part.Length<=serial.cbSerialization);
        return std::wstring(reinterpret_cast<wchar_t*>(serial.rgbSerialization+offset),part.Length/2);
    };
    assert(check(logon->Logon.UserName)==L"NanoSynthetic");
    assert(check(logon->Logon.Password)!=L"FakePassword");
    assert(logon->Logon.MessageType==(use==CPUS_LOGON ? KerbInteractiveLogon : KerbWorkstationUnlockLogon));
    SecureZeroMemory(serial.rgbSerialization,serial.cbSerialization);
    CoTaskMemFree(serial.rgbSerialization);
    tile.UnAdvise();
    assert(events.count==1);
}

void testDll(){
    HMODULE dll=LoadLibraryExW(L"NanoProvider.dll",nullptr,
         LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(dll);
#pragma warning(push)
#pragma warning(disable:4191)
    auto get=reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll,"DllGetClassObject"));
    auto unload=reinterpret_cast<decltype(&DllCanUnloadNow)>(GetProcAddress(dll,"DllCanUnloadNow"));
#pragma warning(pop)
    assert(get && unload && unload()==S_OK);
    {
        ComPtr<IClassFactory> factory;
        assert(SUCCEEDED(get(providerId,IID_PPV_ARGS(&factory))));
        ComPtr<ICredentialProvider> p;
        assert(SUCCEEDED(factory->CreateInstance(nullptr,IID_PPV_ARGS(&p))));
        assert(unload()==S_FALSE);
        ComPtr<ICredentialProviderSetUserArray> a;
        assert(SUCCEEDED(p.As(&a)));
        assert(FAILED(p->SetUsageScenario(CPUS_CREDUI,0)));
        assert(FAILED(p->SetUsageScenario(CPUS_CHANGE_PASSWORD,0)));
        if(!GetSystemMetrics(SM_REMOTESESSION)) assert(SUCCEEDED(p->SetUsageScenario(CPUS_LOGON,0)));
        DWORD n=0,index=0;BOOL automatic=TRUE;
        assert(SUCCEEDED(p->GetCredentialCount(&n,&index,&automatic)));
        assert(n==0 && !automatic && index==CREDENTIAL_PROVIDER_NO_DEFAULT);
        assert(SUCCEEDED(p->GetFieldDescriptorCount(&n)) && n==Fields);
        for(DWORD i=0;i<n;++i) {
            CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR *fd=nullptr;
            assert(SUCCEEDED(p->GetFieldDescriptorAt(i,&fd)) && fd->dwFieldID==i);
            CoTaskMemFree(fd->pszLabel);CoTaskMemFree(fd);
        }
    }
    assert(unload()==S_OK);
    FreeLibrary(dll);
}
}
int wmain(){
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
    assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    nano::testDll();
    wprintf(L"PASS COM activation, field metadata, unsupported scenarios and unload\n");
    nano::initFixture();
    nano::testTile(CPUS_LOGON);
    nano::testTile(CPUS_UNLOCK_WORKSTATION);
    wprintf(L"PASS no approval, deselection, PIN-only tile, protected local sign-in and unlock packing\n");
    CoUninitialize();
}
