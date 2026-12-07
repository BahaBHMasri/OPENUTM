#include <Arduino.h>

// HTTP, FAT filesystem and camera calls share the Arduino loop task.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);
#include <WiFi.h>
#include <WebServer.h>
#include <SD_MMC.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <cstring>
#include "esp_camera.h"
#include "driver/gpio.h"
#include "sd_cleanup.h"

#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

#ifndef CAMERA_ID
#define CAMERA_ID 2
#endif
static_assert(CAMERA_ID == 1 || CAMERA_ID == 2, "Camera ID must be 1 or 2");
constexpr int TRIGGER_PIN = 1; // U0T: dedicated trigger; disconnect while flashing.
const char *SSID = "UTM", *PASSWORD = "";
// Bounded RAM log: UART0 TX is now the trigger input, never print to it.
class CameraLog : public Print {
  char buffer[4096] = {};
  size_t next=0, used=0;
public:
  using Print::write;
  size_t write(uint8_t value) override {
    buffer[next]=static_cast<char>(value); next=(next+1)%sizeof(buffer);
    if (used<sizeof(buffer)) ++used;
    return 1;
  }
  String snapshot() const {
    String text; text.reserve(used);
    size_t first=(next+sizeof(buffer)-used)%sizeof(buffer);
    for(size_t i=0;i<used;++i) text+=buffer[(first+i)%sizeof(buffer)];
    return text;
  }
} diagnosticLog;

WebServer server(80);
bool cameraOK = false, sdOK = false;
String armedID, savedID, errorMessage;
volatile bool pendingTrigger = false;
portMUX_TYPE triggerMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t armedAt = 0, imageCount = 0;
// One SD data line at normal transfer speed; initialization still probes slowly.
int sdFrequency = 20000; // kHz (20 MHz)
bool wasConnected = false;
uint32_t reconnectAt = 0;
String activeTest, preparingTest, prepareState="idle";
struct CardStore {
  // Enumerate names without opening children: distinguish an empty directory
  // from a read/stat failure and skip the FAT directory entries . and ...
  int first(const std::string& path,std::string& child,bool& directory) {
    const std::string full="/sdcard"+path;
    errno=0; DIR *dir=opendir(full.c_str());
    if (!dir) { report("open directory",path,errno); return -1; }
    struct dirent *entry;
    for (;;) {
      errno=0; entry=readdir(dir);
      if (!entry) { int code=errno; closedir(dir); if (code) { report("read directory",path,code); return -1; } return 0; }
      if (strcmp(entry->d_name,".") && strcmp(entry->d_name,"..")) break;
    }
    child=(path=="/" ? path : path+"/")+entry->d_name;
    closedir(dir);
    struct stat info={}; errno=0;
    if (stat(("/sdcard"+child).c_str(),&info)!=0) { report("stat",child,errno); return -1; }
    directory=S_ISDIR(info.st_mode); return 1;
  }
  void report(const char *operation,const std::string& path,int code) {
    diagnosticLog.printf("SD cleanup FAILED: %s [%s], errno=%d (%s)\n",operation,path.c_str(),code,strerror(code));
  }
  bool removeFile(const std::string& path) {
    errno=0; bool ok=SD_MMC.remove(path.c_str()); int code=errno;
    if (!ok) report("remove file",path,code);
    return ok;
  }
  bool removeDir(const std::string& path) {
    errno=0; bool ok=SD_MMC.rmdir(path.c_str()); int code=errno;
    if (!ok) report("remove directory",path,code);
    return ok;
  }
};
CardStore cardStore;


void ARDUINO_ISR_ATTR triggerISR() {
  portENTER_CRITICAL_ISR(&triggerMux);
  pendingTrigger = true;
  portEXIT_CRITICAL_ISR(&triggerMux);
}
void clearTrigger() {
  detachInterrupt(digitalPinToInterrupt(TRIGGER_PIN));
  portENTER_CRITICAL(&triggerMux);
  pendingTrigger = false;
  portEXIT_CRITICAL(&triggerMux);
}
bool takeTrigger() {
  portENTER_CRITICAL(&triggerMux);
  bool value = pendingTrigger;
  pendingTrigger = false;
  portEXIT_CRITICAL(&triggerMux);
  return value;
}
bool validID(const String &s) {
  if (s.length() != 17 || s[8] != '-') return false;
  for (size_t i = 0; i < s.length(); ++i)
    if (i != 8 && !isxdigit(static_cast<unsigned char>(s[i]))) return false;
  return true;
}
bool validName(const String &s) {
  return s.length() == 21 && s.endsWith(".jpg") && validID(s.substring(0, 17));
}
void logStack(const char *stage) {
  // ESP-IDF reports the historical minimum unused task stack in bytes.
  diagnosticLog.printf("STACK [%s]: minimum free=%u bytes, loop allocation=%u bytes\n",
    stage, static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
    static_cast<unsigned>(getArduinoLoopTaskStackSize()));
}
void prepareCardStep() {
  if (prepareState!="clearing") return;
  sdcleanup::Failure failure;
  auto result=sdcleanup::step(cardStore,"/",0,&failure);
  if (result==sdcleanup::Result::Error) {
    prepareState="error"; errorMessage="sd_clear_failed";
    diagnosticLog.printf("SD cleanup BLOCKED: reason=%s depth=%u parent=[%s] child=[%s]\n",
      failure.reason,failure.depth,failure.path.c_str(),failure.child.c_str());
    if (!failure.child.empty()) {
      diagnosticLog.print("Child path bytes (first 96): ");
      for (size_t i=0;i<failure.child.size() && i<96;++i)
        diagnosticLog.printf("%02X ",static_cast<unsigned char>(failure.child[i]));
      diagnosticLog.println();
    }
    logStack("cleanup failed");
    diagnosticLog.println("SD cleanup aborted; no test capture started."); return;
  }
  if (result!=sdcleanup::Result::Empty) return;
  if (!SD_MMC.mkdir("/images")) { prepareState="error"; errorMessage="image_directory_failed"; return; }
  File marker=SD_MMC.open("/current-test.txt",FILE_WRITE);
  bool ok=marker && marker.print(preparingTest)==preparingTest.length();
  if (marker) { marker.flush(); marker.close(); }
  if (ok) { File check=SD_MMC.open("/current-test.txt"); ok=check && check.readString()==preparingTest; check.close(); }
  if (!ok) { prepareState="error"; errorMessage="test_marker_failed"; return; }
  activeTest=preparingTest; imageCount=0; savedID=""; errorMessage=""; prepareState="ready";
  diagnosticLog.printf("PREPARED %s: SD cleared\n",activeTest.c_str());
}
void prepareCard() {
  String test=server.arg("test");
  if (!validID(test)) { server.send(400,"text/plain","invalid_test"); return; }
  if (!sdOK || !cameraOK) { server.send(503,"text/plain",errorMessage); return; }
  if (prepareState=="clearing") { server.send(test==preparingTest?202:409,"text/plain","clearing"); return; }
  if (test==activeTest) { server.send(200,"text/plain","ready"); return; } // Idempotent retry, including after reboot.
  if (!armedID.isEmpty()) { server.send(409,"text/plain","armed"); return; }
  // Invalidate the old session before deleting anything. A restart can never
  // mistake a partially cleared card for a completed preparation.
  if (SD_MMC.exists("/current-test.txt") && !SD_MMC.remove("/current-test.txt")) {
    server.send(500,"text/plain","test_marker_remove_failed"); return;
  }
  clearTrigger(); activeTest=""; savedID=""; imageCount=0;
  preparingTest=test; prepareState="clearing"; errorMessage="";
  diagnosticLog.printf("PREPARING %s: clearing SD\n",test.c_str());
  server.send(202,"text/plain","clearing");
}
bool correctTest() { return !activeTest.isEmpty() && server.arg("test")==activeTest && prepareState!="clearing" && prepareState!="error"; }
void capture() {
  if (armedID.isEmpty() || !cameraOK || !sdOK) return;
  diagnosticLog.printf("TRIGGER received: %s\n",armedID.c_str());
  const uint32_t captureStarted=millis();
  String id = armedID;
  armedID = "";
  if (millis()-armedAt > 15000) { errorMessage="trigger_timeout"; return; }
  String temp="/images/"+id+".tmp", final="/images/"+id+".jpg";
  if (SD_MMC.exists(final)) { errorMessage="already_saved"; return; }
  // Flush any queued pre-trigger frame, then request a new frame.
  camera_fb_t *frame=esp_camera_fb_get();
  if (frame) esp_camera_fb_return(frame);
  frame=esp_camera_fb_get();
  if (!frame) { errorMessage="capture_failed"; diagnosticLog.println(errorMessage); return; }
  const size_t size=frame->len;
  bool ok=frame->format==PIXFORMAT_JPEG && size>=4 && frame->buf[0]==0xff && frame->buf[1]==0xd8;
  if (!ok) { esp_camera_fb_return(frame); errorMessage="invalid_jpeg"; return; }
  const uint32_t writeStarted=millis();
  File file=SD_MMC.open(temp,FILE_WRITE);
  ok=file && file.write(frame->buf,size)==size;
  if (file) { file.flush(); file.close(); }
  esp_camera_fb_return(frame);
  if (ok) { File check=SD_MMC.open(temp,FILE_READ); ok=check && check.size()==size; check.close(); }
  if (ok) ok=SD_MMC.rename(temp,final);
  if (ok) { savedID=id; ++imageCount; errorMessage=""; diagnosticLog.printf("SAVED %s (%u bytes), capture+save=%lu ms, storage=%lu ms\n",final.c_str(),static_cast<unsigned>(size),static_cast<unsigned long>(millis()-captureStarted),static_cast<unsigned long>(millis()-writeStarted)); }
  else { SD_MMC.remove(temp); errorMessage="sd_write_failed"; diagnosticLog.println(errorMessage); }
  clearTrigger(); // Drop bounce / extra edges during this capture.
}
// Camera 2 profile from the user's CameraWebServer screenshots.
// Advanced register/PLL/window fields are unsent form defaults, not readback.
// Keep standard UXGA timing/window; focus remains the lens's physical setting.
bool applyCamera2Profile() {
  sensor_t *s=esp_camera_sensor_get();
  if (!s) return false;
  int failures=0;
  auto check=[&](const char *name,int result) {
    if (result!=0) { ++failures; diagnosticLog.printf("Camera profile failed: %s (%d)\n",name,result); }
  };
  check("brightness",s->set_brightness(s,0));
  check("contrast",s->set_contrast(s,0));
  check("saturation",s->set_saturation(s,0));
  check("special_effect",s->set_special_effect(s,0));
  check("whitebal",s->set_whitebal(s,1));
  check("awb_gain",s->set_awb_gain(s,1));
  check("wb_mode",s->set_wb_mode(s,0));
  check("exposure_ctrl",s->set_exposure_ctrl(s,1));
  check("aec2",s->set_aec2(s,1));
  check("ae_level",s->set_ae_level(s,0));
  check("gain_ctrl",s->set_gain_ctrl(s,1));
  check("gainceiling",s->set_gainceiling(s,GAINCEILING_2X));
  check("bpc",s->set_bpc(s,0));
  check("wpc",s->set_wpc(s,1));
  check("raw_gma",s->set_raw_gma(s,0));
  check("lenc",s->set_lenc(s,1));
  check("hmirror",s->set_hmirror(s,0));
  check("vflip",s->set_vflip(s,0));
  check("dcw",s->set_dcw(s,0));
  check("colorbar",s->set_colorbar(s,0));
  if (!failures) diagnosticLog.println("Camera 2 profile: UXGA 1600x1200, JPEG quality 4, XCLK 20 MHz; applied.");
  return failures==0;
}
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  // ROM boot messages precede setup; release UART0 TX before using GPIO1.
  Serial.end();
  gpio_reset_pin(static_cast<gpio_num_t>(TRIGGER_PIN));
  // Internal pull-up supplies idle HIGH; S3 only pulls LOW to trigger.
  pinMode(TRIGGER_PIN, INPUT_PULLUP);
  delay(500);
  diagnosticLog.printf("\nDIC camera %d starting\n", CAMERA_ID);
  diagnosticLog.println("Firmware: dic-camera-v13-arm (1-bit SD, 20 MHz; trigger U0T/GPIO1, internal pull-up)");
  // AI-Thinker layout: PWDN is active HIGH. Mount SD before enabling
  // sensor clock / PSRAM capture buffers / Wi-Fi.
  digitalWrite(32,HIGH); pinMode(32,OUTPUT);
  // Pull up CMD and SD data lines before initialization, including unused DAT lines.
  // The controller trigger must connect to U0T/GPIO1, never GPIO13.
  for (int pin : {2,4,12,13,15}) {
    pinMode(pin,INPUT_PULLUP);
    gpio_pulldown_dis(static_cast<gpio_num_t>(pin));
    gpio_pullup_en(static_cast<gpio_num_t>(pin));
  }
  delay(100);
  diagnosticLog.printf("SD init: 1-bit CLK=14 CMD=15 D0=2; trigger=1 reads %d\n",digitalRead(TRIGGER_PIN));
  diagnosticLog.println("Mounting SD before camera and Wi-Fi; no formatting.");
  sdOK = SD_MMC.begin("/sdcard", true, false, sdFrequency);
  // Initialization already probes at a low clock. A lower transfer-speed
  // retry cannot repair an OCR timeout; report the first failure directly.
  if (!sdOK) errorMessage="sd_init_failed";
  else {
    diagnosticLog.printf("SD mounted: %llu MB, bus %d kHz\n",SD_MMC.cardSize()/(1024ULL*1024ULL),sdFrequency);
    if (!SD_MMC.exists("/images") && !SD_MMC.mkdir("/images")) { sdOK=false; errorMessage="image_directory_failed"; }
  }
  if (sdOK) {
    File dir=SD_MMC.open("/images");
    if (!dir || !dir.isDirectory()) { sdOK=false; errorMessage="image_directory_failed"; }
    else for (File f=dir.openNextFile(); f; f=dir.openNextFile()) {
      if (!f.isDirectory() && validName(String(f.name()))) ++imageCount;
      f.close();
    }
    dir.close();
  }
  if (sdOK && SD_MMC.exists("/current-test.txt")) {
    File marker=SD_MMC.open("/current-test.txt"); String test=marker.readString(); marker.close();
    if (validID(test)) { activeTest=test; prepareState="ready"; }
  }
  // DAT1 is unused after initialization in 1-bit mode; keep the flash LED off.
  digitalWrite(4,LOW); pinMode(4,OUTPUT);
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0; c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = 5; c.pin_d1 = 18; c.pin_d2 = 19; c.pin_d3 = 21;
  c.pin_d4 = 36; c.pin_d5 = 39; c.pin_d6 = 34; c.pin_d7 = 35;
  c.pin_xclk = 0; c.pin_pclk = 22; c.pin_vsync = 25; c.pin_href = 23;
  c.pin_sccb_sda = 26; c.pin_sccb_scl = 27; c.pin_pwdn = 32; c.pin_reset = -1;
  c.xclk_freq_hz = 20000000; c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_UXGA; c.jpeg_quality = 4; c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM; c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  if (!psramFound()) errorMessage = "psram_not_found";
  else {
    esp_err_t result = esp_camera_init(&c);
    cameraOK = result == ESP_OK;
    if (!cameraOK) errorMessage = "camera_init_failed";
    else if (!applyCamera2Profile()) { cameraOK=false; errorMessage="camera_profile_failed"; }
  }
  pinMode(TRIGGER_PIN, INPUT_PULLUP);
  // Interrupt is enabled only by an accepted /arm request, never during Wi-Fi startup.
  diagnosticLog.printf("Camera=%s SD=%s PSRAM=%u bytes\n", cameraOK ? "OK" : "FAIL", sdOK ? "OK" : "FAIL", ESP.getPsramSize());
  WiFi.mode(WIFI_STA); WiFi.setSleep(false);
  diagnosticLog.printf("Camera identity: ID=%d, IP=192.168.4.%d\n",CAMERA_ID,10+CAMERA_ID);
  WiFi.config(IPAddress(192,168,4,10 + CAMERA_ID), IPAddress(192,168,4,1), IPAddress(255,255,255,0));
  WiFi.setAutoReconnect(true); WiFi.begin(SSID, PASSWORD);
  server.on("/diagnostics", HTTP_GET, [] { server.send(200,"text/plain",diagnosticLog.snapshot()); });
  server.on("/status", HTTP_GET, [] {
    String body = "camera=" + String(CAMERA_ID) + "\nready=" + String(cameraOK && sdOK && prepareState!="clearing" && prepareState!="error" ? 1 : 0)
      + "\nfirmware=dic-camera-v13-arm" + "\ntest=" + activeTest + "\npreparing_test=" + preparingTest + "\nprepare_state=" + prepareState
      + "\ncamera_ready=" + String(cameraOK ? 1 : 0) + "\nsd_frequency_khz=" + String(sdFrequency)
      + "\nsd_ready=" + String(sdOK ? 1 : 0) + "\nfiles=" + String(imageCount)
      + "\ntrigger_pin=1" + "\ntrigger_level=" + String(digitalRead(TRIGGER_PIN))
      + "\narmed=" + armedID + "\nsaved=" + savedID + "\nerror=" + errorMessage + "\n";
    server.send(200, "text/plain", body);
  });
  server.on("/prepare",HTTP_POST,prepareCard);
  server.on("/arm", HTTP_POST, [] {
    if (!correctTest()) { server.send(409,"text/plain","test_not_prepared"); return; }
    String id = server.arg("id");
    if (!cameraOK || !sdOK) { server.send(503, "text/plain", errorMessage); return; }
    if (!validID(id)) { server.send(400, "text/plain", "invalid_id"); return; }
    if (!armedID.isEmpty()) { server.send(409, "text/plain", "already_armed"); return; }
    // Arming must not block on camera frames or SD access. Capture checks for
    // existing filenames and discards a buffered frame after the trigger.
    if (id==savedID) { server.send(409, "text/plain", "already_saved"); return; }
    clearTrigger();
    if (digitalRead(TRIGGER_PIN)!=HIGH) {
      errorMessage="trigger_line_low";
      diagnosticLog.println("Cannot arm: U0T/GPIO1 is LOW while controller should be idle.");
      server.send(409,"text/plain",errorMessage); return;
    }
    errorMessage = ""; armedID = id; armedAt = millis();
    attachInterrupt(digitalPinToInterrupt(TRIGGER_PIN), triggerISR, FALLING);
    diagnosticLog.printf("ARMED %s: waiting for GPIO1 falling edge\n",id.c_str());
    server.send(200, "text/plain", id);
  });
  server.on("/cancel", HTTP_POST, [] { armedID = ""; clearTrigger(); server.send(200, "text/plain", "OK"); });
  server.on("/list", HTTP_GET, [] {
    if (!correctTest()) { server.send(409,"text/plain","test_mismatch"); return; }
    if (!sdOK) { server.send(503, "text/plain", "sd_init_failed"); return; }
    if (!armedID.isEmpty()) { server.send(409, "text/plain", "armed"); return; }
    File dir = SD_MMC.open("/images");
    if (!dir || !dir.isDirectory()) { server.send(500,"text/plain","image_directory_failed"); return; }
    server.setContentLength(CONTENT_LENGTH_UNKNOWN); server.send(200, "text/plain", "");
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String name = f.name();
      if (!f.isDirectory() && validName(name)) server.sendContent(name + "\t" + String(f.size()) + "\n");
      f.close();
    }
    dir.close(); server.sendContent("");
  });
  server.on("/image", HTTP_GET, [] {
    if (!correctTest()) { server.send(409,"text/plain","test_mismatch"); return; }
    String name = server.arg("name");
    if (!sdOK || !armedID.isEmpty()) { server.send(409, "text/plain", "not_available"); return; }
    if (!validName(name)) { server.send(400, "text/plain", "invalid_name"); return; }
    File f = SD_MMC.open("/images/" + name, FILE_READ);
    if (!f) { server.send(404, "text/plain", "not_found"); return; }
    server.streamFile(f, "image/jpeg"); f.close();
  });
  server.begin();
  diagnosticLog.printf("Waiting for Wi-Fi %s; address 192.168.4.%d\n", SSID, 10 + CAMERA_ID);
}
void loop() {
  prepareCardStep();
  if (takeTrigger()) { clearTrigger(); if (prepareState!="clearing" && prepareState!="error") capture(); }
  if (!armedID.isEmpty() && millis() - armedAt > 15000) { diagnosticLog.printf("TRIGGER timeout: %s\n",armedID.c_str()); clearTrigger(); armedID = ""; errorMessage = "trigger_timeout"; }
  server.handleClient();
  bool connected=WiFi.status()==WL_CONNECTED;
  if (connected && !wasConnected) diagnosticLog.printf("Wi-Fi connected. Camera %d: %s, MAC=%s\n",CAMERA_ID,WiFi.localIP().toString().c_str(),WiFi.macAddress().c_str());
  if (!connected && wasConnected) diagnosticLog.printf("Camera %d Wi-Fi disconnected; status=%d\n",CAMERA_ID,static_cast<int>(WiFi.status()));
  if (!connected && millis()-reconnectAt>10000) { reconnectAt=millis(); WiFi.reconnect(); }
  wasConnected=connected;
  delay(1);
}
