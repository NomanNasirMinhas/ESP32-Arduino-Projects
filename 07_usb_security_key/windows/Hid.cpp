#include "Nano.h"
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
namespace nano {
namespace {
using Frame=std::array<Byte,65>; // Windows prefixes even unnumbered reports with ID 0
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE raw):h(raw){}
    ~Handle(){ if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
    Handle(const Handle&)=delete;
};
struct List {
    HDEVINFO h;
    ~List(){if(h!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(h);}
};
bool ourInterface(HANDLE h) {
    HIDD_ATTRIBUTES attr={sizeof attr};
    PHIDP_PREPARSED_DATA pp=nullptr;
    if(!HidD_GetAttributes(h,&attr) || attr.VendorID!=0x2341 || attr.ProductID!=0x0070 ||
       !HidD_GetPreparsedData(h,&pp)) return false;
    HIDP_CAPS caps{};
    auto rc=HidP_GetCaps(pp,&caps);
    HidD_FreePreparsedData(pp);
    return rc==HIDP_STATUS_SUCCESS && caps.UsagePage==0xf1d0 && caps.Usage==1 &&
           caps.InputReportByteLength==65 && caps.OutputReportByteLength==65;
}
std::wstring locate() {
    GUID hid;
    HidD_GetHidGuid(&hid);
    List devs{SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE)};
    require(devs.h!=INVALID_HANDLE_VALUE,L"USB device enumeration failed.");
    std::wstring path;
    SP_DEVICE_INTERFACE_DATA iface={sizeof iface};
    for(DWORD i=0;SetupDiEnumDeviceInterfaces(devs.h,nullptr,&hid,i,&iface);++i) {
        DWORD n=0;
        SetupDiGetDeviceInterfaceDetailW(devs.h,&iface,nullptr,0,&n,nullptr);
        if(n<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || n>65536) continue;
        Bytes buf(n);
        auto data=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        data->cbSize=sizeof(*data);
        if(!SetupDiGetDeviceInterfaceDetailW(devs.h,&iface,data,n,nullptr,nullptr)) continue;
        if(!wcsstr(data->DevicePath,L"vid_2341&pid_0070") && !wcsstr(data->DevicePath,L"VID_2341&PID_0070")) continue;
        Handle h(CreateFileW(data->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));
        if(h.h==INVALID_HANDLE_VALUE || !ourInterface(h.h)) continue;
        require(path.empty(),L"Connect just one Arduino Nano ESP32.");
        path=data->DevicePath;
    }
    require(!path.empty(),L"Nano FIDO interface unavailable. Pass the full Arduino USB device to the VM and run setup elevated.");
    return path;
}
class Hid final:public Device {
    Handle io;
    std::array<Byte,4> cid{255,255,255,255};
    ULONGLONG end=0;
    void transfer(bool writing,Frame &f) {
        Handle event(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        require(event.h!=nullptr);
        OVERLAPPED op={}; op.hEvent=event.h;
        DWORD count=0;
        auto now=GetTickCount64();
        require(now<end,L"Nano timed out. Release and tap the button when it flashes blue.");
        BOOL ok=writing ? WriteFile(io.h,f.data(),65,&count,&op) : ReadFile(io.h,f.data(),65,&count,&op);
        if(!ok && GetLastError()==ERROR_IO_PENDING) {
            if(WaitForSingleObject(event.h,DWORD(end-now))!=WAIT_OBJECT_0) {
                CancelIoEx(io.h,&op);
                GetOverlappedResult(io.h,&op,&count,TRUE);
                throw Error{L"Nano timed out. Press the ELEGOO button when it flashes blue."};
            }
            ok=GetOverlappedResult(io.h,&op,&count,FALSE);
        }
        require(ok && count==65,L"USB transfer failed. Check VMware USB passthrough.");
    }
    void transmit(Byte cmd,const Byte *p,size_t n) {
        require(n<=2048);
        size_t pos=0; Byte seq=0;
        do {
            Frame f{};
            memcpy(f.data()+1,cid.data(),4);
            size_t offset=pos ? 6 : 8;
            if(!pos){f[5]=cmd;f[6]=Byte(n>>8);f[7]=Byte(n);}
            else f[5]=seq++;
            size_t take=std::min(n-pos,65-offset);
            if(take) memcpy(f.data()+offset,p+pos,take);
            transfer(true,f);
            pos+=take;
        } while(pos<n);
    }
    Bytes receive(Byte cmd) {
        Bytes result;
        unsigned seq=0;size_t n=0;
        for(;;) {
            Frame f{};
            transfer(false,f);
            if(f[0] || memcmp(f.data()+1,cid.data(),4)) continue;
            if(f[5]==0xbb) continue;
            require(f[5]!=0xbf,L"Nano USB channel busy or reset. Reconnect and try again.");
            size_t offset=result.empty()?8:6;
            if(result.empty()) {
                require(f[5]==cmd);
                n=(size_t(f[6])<<8)+f[7];
                require(n && n<=2048);
            } else require(f[5]==seq++);
            size_t take=std::min(n-result.size(),65-offset);
            result.insert(result.end(),f.data()+offset,f.data()+offset+take);
            if(result.size()==n) return result;
        }
    }
public:
    explicit Hid(const std::wstring &path):
      io(CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                  nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr)) {
        require(io.h!=INVALID_HANDLE_VALUE && ourInterface(io.h),L"FIDO device access denied. Use an elevated VM terminal.");
        Byte nonce[8];
        require(BCryptGenRandom(nullptr,nonce,8,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0);
        end=GetTickCount64()+3000;
        transmit(0x86,nonce,8);
        auto init=receive(0x86);
        require(init.size()==17 && !memcmp(init.data(),nonce,8) && (init[16]&4));
        memcpy(cid.data(),init.data()+8,4);
    }
    Bytes exchange(const Byte *p,size_t size) override {
        end=GetTickCount64()+((*p==1 || *p==2) ? 15000 : 4500);
        try {
            transmit(0x90,p,size);
            return receive(0x90);
        } catch(...) {
            end=GetTickCount64()+150;
            try {transmit(0x91,nullptr,0);} catch(...) {}
            throw;
        }
    }
};
}
std::unique_ptr<Device> openNano() {return std::make_unique<Hid>(locate());}
}
