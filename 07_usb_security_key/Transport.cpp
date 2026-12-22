#include <Arduino.h>
#include <atomic>
#include "USB.h"
#include "esp32-hal-tinyusb.h"
#include "bootloader_random.h"
#include "esp_random.h"
#include "Authenticator.h"
#include "Transport.h"

#if ARDUINO_USB_MODE || !CONFIG_TINYUSB_HID_ENABLED
#error This sketch needs the Nano ESP32 normal TinyUSB board option.
#endif

namespace {
// CTAPHID usage page F1D0, authenticator usage 01, no report ID.
constexpr uint8_t descriptor[]={
  0x06,0xd0,0xf1, 0x09,0x01, 0xa1,0x01,
  0x09,0x20, 0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x40, 0x81,0x02,
  0x09,0x21, 0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x40, 0x91,0x02, 0xc0
};
struct Frame {uint8_t data[64];};
QueueHandle_t incoming=nullptr;
uint16_t loadHid(uint8_t *dst,uint8_t *itf) {
  uint8_t ep=tinyusb_get_free_duplex_endpoint();
  if (!ep) return 0;
  uint8_t str=tinyusb_add_string_descriptor("Nano FIDO2 Lab");
  const uint8_t d[]={TUD_HID_INOUT_DESCRIPTOR(*itf,str,HID_ITF_PROTOCOL_NONE,
                      sizeof descriptor,ep,uint8_t(0x80|ep),64,1)};
  ++*itf;
  memcpy(dst,d,sizeof d);
  return sizeof d;
}
// Appending the HID interface keeps the existing DFU and serial indices stable.
struct RegisterHid {
  bool ready;
  RegisterHid() {
    incoming=xQueueCreate(48,sizeof(Frame));
    ready=incoming && tinyusb_enable_interface(USB_INTERFACE_CUSTOM,TUD_HID_INOUT_DESC_LEN,loadHid)==ESP_OK;
  }
} registration;
}

extern "C" const uint8_t *tud_hid_descriptor_report_cb(uint8_t) {return descriptor;}
extern "C" uint16_t tud_hid_get_report_cb(uint8_t,uint8_t,hid_report_type_t,uint8_t*,uint16_t) {return 0;}
extern "C" void tud_hid_set_report_cb(uint8_t,uint8_t id,hid_report_type_t type,const uint8_t *p,uint16_t n) {
  if (!id && (type==HID_REPORT_TYPE_OUTPUT || type==HID_REPORT_TYPE_INVALID) && n==64 && incoming)
    xQueueSend(incoming,p,0);
}

namespace {
constexpr uint8_t PING=0x81, INIT=0x86, WINK=0x88, CBOR=0x90, CANCEL_HID=0x91, KEEPALIVE=0xbb, ERROR_HID=0xbf;
constexpr uint32_t BROADCAST=0xffffffffU;
uint32_t read32(const uint8_t *p) {
  return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
}
void put32(uint8_t *p,uint32_t v) {
  p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}
bool send(uint32_t cid,uint8_t cmd,const uint8_t *data,size_t len) {
  uint8_t seq=0;
  size_t sent=0;
  do {
    Frame frame={};
    auto p=frame.data;
    put32(p,cid);
    size_t off=sent ? 5 : 7;
    if (!sent) {p[4]=cmd; p[5]=len>>8; p[6]=len;}
    else p[4]=seq++;
    size_t n=min(len-sent,64-off);
    if (n) memcpy(p+off,data+sent,n);
    uint32_t start=millis();
    while (!tud_hid_n_ready(0)) {
      if (uint32_t(millis()-start)>150) return false;
      delay(1);
    }
    if (!tud_hid_n_report(0,0,p,64)) return false;
    sent+=n;
  } while (sent<len);
  return true;
}
void error(uint32_t cid,uint8_t code) {send(cid,ERROR_HID,&code,1);}

enum Color {DARK=0, BLUE=1, GREEN=2, CYAN=3, RED=4, AMBER=6};
void led(Color c) {
  static int previous=-1;
  if (previous==c) return;
  previous=c;
  digitalWrite(LED_RED,(c&4) ? LOW : HIGH);
  digitalWrite(LED_GREEN,(c&2) ? LOW : HIGH);
  digitalWrite(LED_BLUE,(c&1) ? LOW : HIGH);
}
uint32_t flashEnd=0;
Color flashColor=DARK;
void flash(Color c) { flashEnd=millis()+650; flashColor=c; }
std::atomic<uint8_t> waiting{0};  // 1 normal approval, 2 reset
std::atomic<bool> stopped{false},started{false},fault{false};
TaskHandle_t worker=nullptr;
QueueHandle_t finished=nullptr;
uint8_t request[key::MAX_MSG],response[key::MAX_MSG];
uint32_t channels[12]={},active=0,keepTime=0,frameTime=0;
unsigned nextChannel=0;
uint16_t needed=0,received=0;
uint8_t command=0,sequence=0;
bool busy=false,discard=false;
uint32_t frames=0,infoCount=0,presses=0;
bool known(uint32_t cid) {
  for (uint32_t c:channels) if (c==cid) return true;
  return false;
}

void runCrypto(void *) {
  if (!key::begin()) {fault=true; vTaskDelete(nullptr); return;}
  started=true;
  for (;;) {
    if (ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(250))) {
      size_t size=key::transact(active,request,needed,response);
      xQueueSend(finished,&size,portMAX_DELAY);
    }
    key::expire();
  }
}

void complete() {
  if (command==PING) send(active,PING,request,needed);
  else if (command==WINK && !needed) {flash(CYAN); send(active,WINK,nullptr,0);}
  else if (command==CBOR && needed) {
    if (request[0]==4) ++infoCount;
    busy=true; stopped=false; discard=false; keepTime=millis();
    xTaskNotifyGive(worker);
    return;
  } else error(active,command==WINK || command==CBOR ? 3 : 1);
  active=0;
}

void receive(const uint8_t *p) {
  ++frames;
  uint32_t cid=read32(p);
  uint8_t cmd=p[4];
  uint16_t n=(uint16_t(p[5])<<8)|p[6];
  if (!cid || (cid==BROADCAST && cmd!=INIT)) {error(cid,0x0b); return;}
  if (cmd==CANCEL_HID) {
    if (active==cid && busy && !n) stopped=true;
    return;
  }
  if (active && active!=cid) {if (cmd&0x80) error(cid,6); return;}
  if (cmd==INIT) {
    if (n!=8) {error(cid,3); return;}
    if (busy) {stopped=true; discard=true;} else active=0;
    uint32_t assigned=cid;
    if (cid==BROADCAST) {
      do {assigned=esp_random();} while (!assigned || assigned==BROADCAST || known(assigned));
      channels[nextChannel++%12]=assigned;
    } else if (!known(cid)) {error(cid,0x0b); return;}
    uint8_t reply[17]={};
    memcpy(reply,p+7,8); put32(reply+8,assigned);
    reply[12]=2; reply[13]=1; reply[16]=0x0d; // wink, CBOR, no legacy MSG
    send(cid,INIT,reply,sizeof reply);
    return;
  }
  if (busy) {if (cmd&0x80) error(cid,6); return;}
  if (!known(cid)) {if (cmd&0x80) error(cid,0x0b); return;}
  if (cmd&0x80) {
    if (active) {error(cid,4); active=0; return;}
    if (n>sizeof request) {error(cid,3); return;}
    needed=n; received=min(uint16_t(57),n); active=cid; command=cmd; sequence=0;
    memcpy(request,p+7,received);
  } else {
    if (!active) return;
    if (cmd!=sequence++) {error(cid,4); active=0; return;}
    size_t amount=min(59,int(needed-received));
    memcpy(request+received,p+5,amount);
    received+=amount;
  }
  frameTime=millis();
  if (received==needed) complete();
}
}

namespace key {
bool cancelled() {return stopped.load();}
Error touch(bool resetting) {
  waiting=resetting ? 2 : 1;
  const uint32_t start=millis();
  bool armed=false,last=false;
  uint32_t changed=start;
  Error result=TIMEOUT;
  while (uint32_t(millis()-start)<30000) {
    if (cancelled()) {result=CANCEL; break;}
    const bool down=digitalRead(D6)==LOW;
    const uint32_t now=millis();
    if (down!=last) {changed=now; last=down;}
    // A held or stuck button can never approve a new operation.
    if (!down && now-changed>=25) armed=true;
    if (down && armed && now-changed>=(resetting ? 5000U : 25U)) {result=OK; break;}
    delay(4);
  }
  waiting=0;
  return result;
}
}

namespace nano {
void begin() {
  pinMode(D6,INPUT_PULLUP);
  pinMode(LED_RED,OUTPUT); pinMode(LED_GREEN,OUTPUT); pinMode(LED_BLUE,OUTPUT);
  led(AMBER);
  // This design uses no ADC, Wi-Fi, BLE or I2S. Keep SAR entropy enabled.
  bootloader_random_enable();
  finished=xQueueCreate(1,sizeof(size_t));
  if (!registration.ready || !finished ||
      xTaskCreatePinnedToCore(runCrypto,"Authenticator",24576,nullptr,1,&worker,1)!=pdPASS) fault=true;
}

void poll() {
  uint32_t now=millis();
  static bool last=false;
  static uint32_t since=0;
  const bool pressed=digitalRead(D6)==LOW;
  if (pressed && !last && now-since>70) {++presses; since=now;}
  last=pressed;
  if (Serial && Serial.available() && Serial.read()=='?') {
    Serial.printf("Nano07 selftest=%s D6=%s presses=%lu frames=%lu getInfo=%lu\r\n",
      fault ? "FAIL" : started ? "OK" : "STARTING",pressed ? "LOW" : "HIGH",
      (unsigned long)presses,(unsigned long)frames,(unsigned long)infoCount);
  }
  if (fault) {led(RED); delay(5); return;}
  if (!started) {delay(1); return;}

  if (busy && !tud_mounted()) {stopped=true; discard=true;}
  Frame f;
  if (xQueueReceive(incoming,&f,0)) receive(f.data);
  now=millis();
  if (busy) {
    size_t size=0;
    if (xQueueReceive(finished,&size,0)) {
      if (!discard) {
        if (stopped) {response[0]=key::CANCEL; size=1;}
        send(active,CBOR,response,size);
        if (request[0]==1 || request[0]==2 || request[0]==7 || request[0]==8)
          flash(response[0] ? RED : GREEN);
      }
      memset(request,0,sizeof request); memset(response,0,sizeof response);
      active=0; busy=false;
    } else if (!discard && now-keepTime>=85) {
      uint8_t status=waiting ? 2 : 1;
      send(active,KEEPALIVE,&status,1); keepTime=now;
    }
  } else if (active && now-frameTime>1000) {error(active,5); active=0;}
  const uint8_t mode=waiting;
  if (mode) led((now/180)%2 ? (mode==2 ? RED : BLUE) : DARK);
  else if (int32_t(flashEnd-now)>0) led(flashColor);
  else led(pressed ? CYAN : DARK);
  delay(1);
}
}
