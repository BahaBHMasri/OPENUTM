#include <Arduino.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "driver/gpio.h"
#include <WiFi.h>
#include <esp_system.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <algorithm>
#include "zip_format.h"

// Two cameras, each with its own active-low trigger output.
#ifndef CAMERA_COUNT
#define CAMERA_COUNT 2
#endif
static_assert(CAMERA_COUNT >= 0 && CAMERA_COUNT <= 2, "Use 0, 1 or 2 cameras");
constexpr int CAMERA1_TRIGGER_PIN = 4;
constexpr int CAMERA2_TRIGGER_PIN = 5;
constexpr uint32_t ALL_TRIGGER_PINS = (1UL << CAMERA1_TRIGGER_PIN) | (1UL << CAMERA2_TRIGGER_PIN);
bool accessPointOK = false;
uint32_t triggerCount = 0;
const char *SSID = "UTM", *PASSWORD = "";
WebServer server(80);
Preferences prefs;
uint32_t sessionID = 0, sequence = 0;
bool sessionOK = false;
String lastResult = "Ready to start a test.";
struct CameraState { bool online=false, ready=false, sd=false; uint32_t files=0; String saved, error, test, preparation; };
CameraState cameras[2];
bool captureBusy=false, manualCapturePending=false;
uint32_t cancelGeneration=0, lastRefresh=0;
struct Entry { int camera; String filename; uint32_t size; uint32_t crc = 0, offset = 0; };

// Both pins are in GPIO output register 0. A single write aligns their edges.
uint32_t triggerPinsFor(uint8_t participants) {
  return ((participants & 1) ? (1UL << CAMERA1_TRIGGER_PIN) : 0)
       | ((participants & 2) ? (1UL << CAMERA2_TRIGGER_PIN) : 0);
}
void idleTriggers() {
  REG_WRITE(GPIO_OUT_W1TS_REG, ALL_TRIGGER_PINS);
  gpio_set_direction(static_cast<gpio_num_t>(CAMERA1_TRIGGER_PIN), GPIO_MODE_INPUT);
  gpio_set_direction(static_cast<gpio_num_t>(CAMERA2_TRIGGER_PIN), GPIO_MODE_INPUT);
}
void pulseTrigger(uint8_t participants) {
  const uint32_t pins=triggerPinsFor(participants);
  if (!pins) return;
  // Preload released levels before enabling open-drain output, only for this pulse.
  REG_WRITE(GPIO_OUT_W1TS_REG,pins);
  if (participants & 1) gpio_set_direction(static_cast<gpio_num_t>(CAMERA1_TRIGGER_PIN), GPIO_MODE_INPUT_OUTPUT_OD);
  if (participants & 2) gpio_set_direction(static_cast<gpio_num_t>(CAMERA2_TRIGGER_PIN), GPIO_MODE_INPUT_OUTPUT_OD);
  REG_WRITE(GPIO_OUT_W1TC_REG,pins);
  delay(5);
  idleTriggers();
  ++triggerCount; // Count frame-pair events, not individual GPIO outputs.
}

#include "web_assets.h"
bool runActive = false, runEnabled = false, runPreparing=false;
constexpr uint8_t configuredMask=(1U<<CAMERA_COUNT)-1;
uint8_t activeMask=0, requestedMask=0;
bool referenceSaved=false, tareRequested=false;
int32_t startReading=0;
String currentTest;
String runSettings;  // Same RAM lifetime as the measurement log.
uint32_t testCounter=0, prepareStarted=0, preparePoll=0;
int prepareCamera=1;
bool prepareRequested=false;
bool participates(int cam) { return (activeMask & (1U<<(cam-1)))!=0; }
bool saveTestSelection() {
  Preferences store;
  if (!store.begin("dic-controller",false)) return false;
  String selection=currentTest+":"+String(activeMask);
  bool ok=store.putString("selection",selection)==selection.length();
  store.end(); return ok;
}

uint32_t runStart = 0, runDuration = 0, runInterval = 2000, nextTrigger = 0;
uint32_t runElapsed = 0, runPulses = 0;
String runPhase = "ready";

#include "dro.h"
#include "motor_link.h"
bool parseMillis(const String&, uint32_t, uint32_t, uint32_t&);
#include "run_log.h"
#include "load_cell.h"
#include "load_cell_page.h"
static_assert(loadcell::DATA_PIN != CAMERA1_TRIGGER_PIN && loadcell::DATA_PIN != CAMERA2_TRIGGER_PIN);
static_assert(loadcell::CLOCK_PIN != CAMERA1_TRIGGER_PIN && loadcell::CLOCK_PIN != CAMERA2_TRIGGER_PIN);

bool parseMillis(const String& text, uint32_t low, uint32_t high, uint32_t& result) {
  if (text.isEmpty() || text.length()>9) return false;
  uint64_t number=0;
  for (size_t i=0;i<text.length();i++) { if (text[i]<'0'||text[i]>'9') return false; number=number*10+text[i]-'0'; }
  if (number<low || number>high) return false;
  result=number; return true;
}
void stopRun(const String& phase) {
  loadcell::disarm();
  bool confirmed=motor::finish(runActive && phase!="complete");
  runlog::end();
  ++cancelGeneration;
  manualCapturePending=false;
  if (runActive) runElapsed = min(millis()-runStart,runDuration);
  runActive=false; runPreparing=false; runPhase=confirmed ? phase : String("error"); idleTriggers();
  if (!confirmed) lastResult="Nano stop unconfirmed. Check the UART link.";
}
void apiStatus() {
  uint32_t elapsed=runActive ? min(millis()-runStart,runDuration) : runElapsed;
  String body="{\"online\":true,\"boot\":"+String(sessionID)+",\"capture_enabled\":"+String(runEnabled?"true":"false")+",\"camera_count\":"+String(CAMERA_COUNT)
    +",\"test_id\":"+jsonText(currentTest)+",\"preparing\":"+String(runPreparing?"true":"false")
    +",\"running\":"+String(runActive?"true":"false")+",\"phase\":\""+runPhase
    +"\",\"elapsed_ms\":"+String(elapsed)+",\"duration_ms\":"+String(runDuration)
    +",\"trigger_count\":"+String(triggerCount)+",\"run_pulses\":"+String(runPulses)
    +",\"clients\":"+String(WiFi.softAPgetStationNum())+",\"capture_busy\":"+String(captureBusy?"true":"false")
    +",\"message\":"+jsonText(lastResult)+",\"cameras\":[";
  for (int i=0;i<CAMERA_COUNT;i++) {
    if (i) body+=",";
    const auto& c=cameras[i];
    body+="{\"id\":"+String(i+1)+",\"online\":"+String(c.online?"true":"false")
      +",\"ready\":"+String(c.ready?"true":"false")+",\"sd\":"+String(c.sd?"true":"false")
      +",\"participant\":"+String(participates(i+1)?"true":"false")+",\"test\":"+jsonText(c.test)+",\"preparation\":"+jsonText(c.preparation)
      +",\"files\":"+String(c.files)+",\"saved\":"+jsonText(c.saved)+",\"error\":"+jsonText(c.error)+"}";
  }
  body += "],\"camera_mask\":" + String(requestedMask) + ",\"run_settings\":";
  body += jsonText(runSettings);
  body += ",\"profiles\":"+cells::json();
  uint32_t skipped;
  size_t recorded=runlog::size(skipped);
  body+=",\"recorded\":"+String(recorded)+",\"skipped\":"+String(skipped)+",\"loadcell\":"+loadcell::json()+",\"dro\":"+dro::json()+",\"motor\":"+motor::json()+",\"position_source\":"+jsonText(motor::pulseSource?"pulses":"dro")+"}";
  server.sendHeader("Cache-Control","no-store"); server.send(200,"application/json",body);
}
void startRun() {
  if (loadcell::busy()) { server.send(409,"text/plain","Wait for the load-cell adjustment to finish."); return; }
  if (runActive || runPreparing || captureBusy || manualCapturePending) { server.send(409,"text/plain","A test is already active."); return; }
  uint32_t interval,duration;
  if (!parseMillis(server.arg("interval_ms"),10,30000,interval) || !parseMillis(server.arg("duration_ms"),1,86400000,duration)
      || (server.arg("enabled")!="0" && server.arg("enabled")!="1")) {
    server.send(400,"text/plain","Check the capture interval and test duration."); return;
  }
  String source=server.arg("source"),type=server.arg("type");
  uint32_t steps,rate;
  if ((source!="pulses" && source!="dro") || (type!="compression" && type!="bend" && type!="tensile") ||
      !parseMillis(server.arg("steps"),1,6400000,steps) ||
      !parseMillis(server.arg("rate_mhz"),1,wiremotion::MAX_RATE_MILLIHZ,rate)) {
    server.send(400,"text/plain","Check the motor settings. Maximum speed is 70.3125 mm/min at 6400 pulses/mm."); return;
  }
  const bool capture=server.arg("enabled")=="1";
  uint32_t mask=configuredMask;
  if (capture && (!configuredMask || (server.hasArg("camera_mask") &&
      !parseMillis(server.arg("camera_mask"),1,configuredMask,mask)))) {
    server.send(400,"text/plain","Invalid camera selection."); return;
  }
  auto cell=loadcell::snapshot();
  if (!cells::matches() || !cell.countsPerN || !loadcell::fresh(cell) || !cell.raw || loadcell::saturated(cell.raw)) {
    server.send(409,"text/plain","Select a calibrated profile and check the HX711."); return;
  }
  if (!cells::plausible(*cells::selected,cell.raw)) {
    server.send(409,"text/plain","Unexpected unloaded reading. Verify the installed cell and retry."); return;
  }
  // Check the entire requested set before clearing either card.
  if (capture) {
    for (int cam=1;cam<=CAMERA_COUNT;cam++) {
      if (!(mask & (1U<<(cam-1)))) continue;
      String body;
      if (!ready(cam,body) || !cameras[cam-1].sd || !field(body,"armed").isEmpty()) {
        server.send(409,"text/plain","Camera "+String(cam)+" is unavailable or busy. Test was not started.");
        return;
      }
    }
  }
  if (!motor::available()) { server.send(409,"text/plain","Nano offline or moving. Check the UART connection."); return; }
  if (!sessionOK || testCounter==UINT32_MAX) { server.send(503,"text/plain","Cannot allocate a new test ID."); return; }
  String settings = server.arg("settings");
  if (settings.length() > 3072) { server.send(400,"text/plain","Test settings too large."); return; }
  char id[18]; snprintf(id,sizeof(id),"%08lx-%08lx",static_cast<unsigned long>(sessionID),static_cast<unsigned long>(++testCounter));
  const String previousTest = currentTest;
  const uint8_t previousMask = activeMask;
  currentTest=id; activeMask=0;
  if (!saveTestSelection()) {
    currentTest = previousTest;
    activeMask = previousMask;
    server.send(503,"text/plain","Cannot save test selection.");
    return;
  }
  runSettings = std::move(settings);
  motor::pulseSource=source=="pulses";
  motor::target=(type=="tensile"?1:-1)*int32_t(steps);
  motor::rate=rate;
  runlog::reset();
  requestedMask=capture ? mask : 0;
  referenceSaved=false; tareRequested=false; startReading=cell.raw;
  // A single persisted record invalidates all previous-test downloads before preparation.
  runInterval=interval; runDuration=duration; runEnabled=capture;
  runElapsed=0; runPulses=0; prepareCamera=1; prepareRequested=false;
  prepareStarted=millis(); preparePoll=0; runPreparing=true; runPhase="preparing";
  lastResult=runEnabled ? "Preparing camera storage…" : "Preparing test…";
  server.send(202,"text/plain",lastResult);
}
void preparationFailed(const String& message) {
  lastResult=message; activeMask=0; saveTestSelection(); stopRun("error");
}
String cameraURL(int cam, const String& path) { return "http://192.168.4." + String(10 + cam) + path; }
int request(int cam, const String& path, String& body, bool post = false, const String& data = "") {
  WiFiClient client; HTTPClient http;
  http.setConnectTimeout(600); http.setTimeout(1200);
  if (!http.begin(client, cameraURL(cam, path))) { body="HTTP initialization failed"; return -1; }
  int code;
  if (post) { http.addHeader("Content-Type", "application/x-www-form-urlencoded"); code = http.POST(data); }
  else code = http.GET();
  body = code > 0 ? http.getString() : "HTTP transport error " + String(code) + ": " + HTTPClient::errorToString(code);
  if (code<0) Serial.printf("Camera %d %s: %s\n",cam,path.c_str(),body.c_str());
  http.end(); return code;
}
String field(const String& body, const String& key) {
  String needle = key + "=";
  int pos = body.startsWith(needle) ? 0 : body.indexOf("\n" + needle);
  if (pos < 0) return "";
  if (pos) pos++;
  pos += needle.length(); int end = body.indexOf('\n', pos);
  return body.substring(pos, end < 0 ? body.length() : end);
}
void updateCamera(int cam, int code, const String& body) {
  auto& c=cameras[cam-1];
  c.online=code==200 && field(body,"camera")==String(cam);
  c.ready=c.online && field(body,"ready")=="1";
  c.sd=c.online && field(body,"sd_ready")=="1";
  c.files=c.online ? field(body,"files").toInt() : 0;
  c.saved=c.online ? field(body,"saved") : "";
  c.error=c.online ? field(body,"error") : "offline";
  c.test=c.online ? field(body,"test") : "";
  c.preparation=c.online ? field(body,"prepare_state") : "";
}
bool ready(int cam, String& body) {
  int code=request(cam,"/status",body); updateCamera(cam,code,body);
  return cameras[cam-1].ready;
}
String jsonText(const String& input) {
  String out="\"";
  for (size_t i=0;i<input.length();i++) {
    char c=input[i];
    if (c=='"' || c=='\\') out+='\\';
    if (static_cast<uint8_t>(c)<32) { out+=' '; continue; }
    out+=c;
  }
  return out+"\"";
}
void cancelCameras() {
  String body;
  for (int cam=1;cam<=CAMERA_COUNT;cam++) if (participates(cam)) request(cam,"/cancel",body,true);
}
bool preparedForRun(int cam) {
  const auto& c=cameras[cam-1];
  return c.online && c.ready && c.sd && c.test==currentTest && c.preparation=="ready";
}
void prepareRunStep() {
  if (!runPreparing) return;
  if (millis()-prepareStarted>180000) { preparationFailed("Camera preparation timed out. Test was not started."); return; }
  while (prepareCamera<=CAMERA_COUNT && !(requestedMask & (1U<<(prepareCamera-1)))) ++prepareCamera;
  if (prepareCamera>CAMERA_COUNT) {
    if (runEnabled && (!requestedMask || activeMask!=requestedMask)) {
      preparationFailed("Camera selection incomplete. Test was not started."); return;
    }
    if (runEnabled && !referenceSaved) {
      lastResult="Saving reference image before motion…";
      // Capture services /stop while waiting. A cancellation must never fall through to START.
      const bool saved=captureImages();
      if (!runPreparing) return;
      if (!saved) { preparationFailed("Reference image failed. "+lastResult); return; }
      referenceSaved=true;
      ++runPulses;
      Serial.printf("Reference saved on mask %u at %lu ms\n",activeMask,(unsigned long)millis());
      return; // Service queued requests before starting motion.
    }
    if (!tareRequested) {
      tareRequested=true;
      lastResult="Zeroing load cell. Keep the fixture unloaded and still…";
      loadcell::collect(1,0);
      return;
    }
    auto cell=loadcell::snapshot();
    if (cell.operation) return;
    if (!cell.tared || !loadcell::fresh(cell)) {
      preparationFailed(String("Zero failed. ")+cell.message); return;
    }
    if (!cells::plausible(*cells::selected,cell.zero) || fabs(cell.zero-startReading)>loadcell::MAX_ZERO_SPAN) {
      preparationFailed("Force changed during preparation. Unload the fixture and retry."); return;
    }
    if (!saveTestSelection()) { preparationFailed("Cannot save prepared test. Test was not started."); return; }
    // The first camera can disconnect while the second one is writing.
    if (runEnabled) {
      for (int cam=1;cam<=CAMERA_COUNT;cam++) {
        if (!participates(cam)) continue;
        const String reference=cameras[cam-1].saved;
        String body;
        if (reference.isEmpty() || !ready(cam,body) || !preparedForRun(cam) ||
            cameras[cam-1].saved!=reference || !cameras[cam-1].error.isEmpty() || !field(body,"armed").isEmpty()) {
          preparationFailed("Camera "+String(cam)+" lost readiness before motion."); return;
        }
        server.handleClient();
        if (!runPreparing) return;
      }
    }
    if (!loadcell::arm()) { preparationFailed("Load cell changed after zeroing. Check the fixture."); return; }
    dro::tareForStart();
    Serial.printf("Requesting motor START at %lu ms\n",(unsigned long)millis());
    if (!motor::start()) { preparationFailed("No Nano start acknowledgement. Check the motor link."); return; }
    runPreparing=false; runActive=true; runPhase="running";
    runStart=millis(); runlog::begin(runStart,runDuration,motor::expected,motor::pulseSource); nextTrigger=runStart+runInterval;
    Serial.printf("Motion acknowledged, logging at %lu ms\n",(unsigned long)runStart);
    lastResult=activeMask ? "Test running." : "Test running without image capture.";
    return;
  }
  if (millis()-preparePoll<200) return;
  preparePoll=millis(); String body; int cam=prepareCamera;
  int code=request(cam,"/status",body); updateCamera(cam,code,body);
  if (!prepareRequested) {
    if (!cameras[cam-1].online) { preparationFailed("Camera "+String(cam)+" disconnected before preparation."); return; }
    if (!cameras[cam-1].sd || field(body,"camera_ready")!="1") { preparationFailed("Camera "+String(cam)+" is not ready. Check its storage and retry."); return; }
    // Do not start any trigger until every selected camera confirms the same test ID.
    code=request(cam,"/prepare",body,true,"test="+currentTest);
    if (code!=200 && code!=202) { preparationFailed("Camera "+String(cam)+" could not clear its card. Test was not started."); return; }
    cameras[cam-1].ready=false;
    cameras[cam-1].preparation="clearing";
    prepareRequested=true;
    lastResult="Clearing camera "+String(cam)+" SD card…";
    return;
  }
  if (!cameras[cam-1].online) { preparationFailed("Camera disconnected while preparing. Test was not started."); return; }
  if (cameras[cam-1].preparation=="error") { preparationFailed("SD cleanup failed on camera "+String(cam)+". Test was not started."); return; }
  if (preparedForRun(cam)) {
    Serial.printf("Camera %d prepared at %lu ms\n",cam,(unsigned long)millis());
    activeMask |= 1U<<(cam-1); ++prepareCamera; prepareRequested=false;
  }
}

bool captureImagesImpl() {
  const uint32_t generation=cancelGeneration;
  if (!activeMask || currentTest.isEmpty()) { lastResult="No camera is assigned to this test."; return false; }
  String body;
  if (!sessionOK || sequence == UINT32_MAX) { lastResult = "Capture ID storage unavailable."; return false; }
  for (int cam=1;cam<=CAMERA_COUNT;cam++) {
    if (!participates(cam)) continue;
    if (!ready(cam,body) || !preparedForRun(cam)) { lastResult = "Camera " + String(cam) + " not ready: " + body; return false; }
  }
  char id[18]; snprintf(id,sizeof(id),"%08lx-%08lx",static_cast<unsigned long>(sessionID),static_cast<unsigned long>(++sequence));
  for (int cam=1;cam<=CAMERA_COUNT;cam++) {
    if (!participates(cam)) continue;
    if (request(cam,"/arm",body,true,"id=" + String(id)+"&test="+currentTest) != 200 || body != id) {
      lastResult = "Arm failed on camera " + String(cam) + ": " + body; cancelCameras(); return false;
    }
  }
  server.handleClient();
  if (generation!=cancelGeneration || (runActive && millis()-runStart>=runDuration)) {
    cancelCameras(); lastResult="Capture cancelled before trigger."; return false;
  }
  pulseTrigger(activeMask);
  bool saved[2] = {!participates(1),!participates(2)}; uint32_t start = millis();
  while (millis() - start < 15000 && !(saved[0] && saved[1])) {
    server.handleClient();
    if (generation!=cancelGeneration) { cancelCameras(); lastResult="Capture wait stopped; check the SD card for this shot."; return false; }
    for (int cam=1;cam<=CAMERA_COUNT;cam++) {
      if (!participates(cam)) continue;
      if (!saved[cam-1]) {
        int code=request(cam,"/status",body); updateCamera(cam,code,body);
        if (code==200) {
          saved[cam-1]=preparedForRun(cam) && cameras[cam-1].saved==id && cameras[cam-1].error.isEmpty();
          if (!saved[cam-1] && !field(body,"error").isEmpty()) {
            lastResult="Camera "+String(cam)+": "+field(body,"error"); cancelCameras(); return false;
          }
        }
      }
    }
    delay(10);
  }
  bool ok = saved[0] && saved[1];
  lastResult = String(id) + (ok ? ": image saved." : ": INCOMPLETE capture.");
  for (int cam=1;cam<=CAMERA_COUNT;cam++) if (participates(cam)) lastResult += " Camera " + String(cam) + ": " + (saved[cam-1] ? "saved." : "unconfirmed.");
  if (!ok) cancelCameras();
  Serial.println(lastResult); return ok;
}
bool captureImages() {
  if (captureBusy) return false;
  captureBusy=true;
  bool ok=captureImagesImpl();
  captureBusy=false;
  lastRefresh=millis();
  if (!ok) Serial.println(lastResult);
  return ok;
}
bool validName(const String& n) {
  if (n.length()!=21 || n[8]!='-' || !n.endsWith(".jpg")) return false;
  for (int i=0;i<17;i++) if (i!=8 && !isxdigit(static_cast<unsigned char>(n[i]))) return false;
  return true;
}
bool listFiles(std::vector<Entry>& entries, String& error) {
  if (!activeMask || currentTest.isEmpty()) { error="No images are assigned to this test."; return false; }
  for (int cam=1;cam<=CAMERA_COUNT;cam++) {
    if (!participates(cam)) continue;
    String body;
    if (!ready(cam,body) || !preparedForRun(cam)) { error="Camera " + String(cam) + " is not ready.\n" + body; return false; }
    if (request(cam,"/list?test="+currentTest,body)!=200) { error="Could not list camera " + String(cam); return false; }
    int pos=0;
    while (pos < static_cast<int>(body.length())) {
      int end=body.indexOf('\n',pos), tab=body.indexOf('\t',pos);
      if (end<0 || tab<pos || tab>end) { error="Invalid file listing"; return false; }
      String name=body.substring(pos,tab), number=body.substring(tab+1,end);
      char *tail; unsigned long size=strtoul(number.c_str(),&tail,10);
      if (!validName(name) || number.isEmpty() || *tail || !size || size>16*1024*1024UL) { error="Invalid image metadata"; return false; }
      if (entries.size()>=2000) { error="Prototype limit: 2000 images per download. Copy older files from the SD cards first."; return false; }
      entries.push_back({cam,name,static_cast<uint32_t>(size)}); pos=end+1;
    }
  }
  std::sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b){ return a.camera==b.camera ? a.filename<b.filename : a.camera<b.camera; });
  return true;
}
std::string zipName(const Entry& e) { return std::string("camera-")+std::to_string(e.camera)+"/"+e.filename.c_str(); }
bool writeAll(WiFiClient& out,const uint8_t* p,size_t n) {
  uint32_t last=millis();
  while (n && out.connected()) {
    size_t sent=out.write(p,n);
    if (sent) { p+=sent; n-=sent; last=millis(); }
    else { if (millis()-last>10000) return false; delay(1); }
  }
  return n==0;
}
bool writeBytes(WiFiClient& out,const std::vector<uint8_t>& bytes) { return writeAll(out,bytes.data(),bytes.size()); }
bool streamImage(WiFiClient& out,Entry& e) {
  WiFiClient upstream; HTTPClient http; http.setConnectTimeout(2000); http.setTimeout(10000);
  if (!http.begin(upstream,cameraURL(e.camera,"/image?name="+e.filename+"&test="+currentTest))) return false;
  if (http.GET()!=200 || http.getSize()!=static_cast<int>(e.size)) { http.end(); return false; }
  uint8_t buffer[4096]; uint32_t remaining=e.size, crc=0xffffffff, last=millis();
  auto *input=http.getStreamPtr(); bool ok=true;
  while (remaining) {
    int available=input->available();
    if (!available) {
      if (!input->connected() || !out.connected() || millis()-last>10000) { ok=false; break; }
      delay(1); continue;
    }
    size_t want=std::min(static_cast<size_t>(remaining),std::min(sizeof(buffer),static_cast<size_t>(available)));
    int got=input->read(buffer,want);
    if (got<=0) { ok=false; break; }
    if (!writeAll(out,buffer,got)) { ok=false; break; }
    crc=zipformat::crcUpdate(crc,buffer,got); remaining-=got; last=millis();
  }
  http.end(); e.crc=crc^0xffffffff; return ok && remaining==0;
}
void download() {
  if (runActive || runPreparing || captureBusy || manualCapturePending) { server.send(409,"text/plain","Stop the test before downloading."); return; }
  std::vector<Entry> entries; String error;
  if (!listFiles(entries,error)) { server.send(503,"text/plain",error); return; }
  if (entries.empty()) { server.send(404,"text/plain","No saved images yet."); return; }
  uint64_t length=22;
  for (const auto& e:entries) length+=30+zipName(e).size()+e.size+16+46+zipName(e).size();
  if (length>0xffffffffULL) { server.send(413,"text/plain","Archive exceeds the prototype's 4 GiB limit."); return; }
  server.sendHeader("Content-Disposition","attachment; filename=\"camera-images.zip\"");
  server.sendHeader("Cache-Control","no-store"); server.sendHeader("Connection","close");
  server.setContentLength(static_cast<size_t>(length)); server.send(200,"application/zip","");
  WiFiClient out=server.client(); uint32_t offset=0; bool ok=true;
  for (auto& e:entries) {
    e.offset=offset; auto header=zipformat::local(zipName(e));
    if (!writeBytes(out,header) || !streamImage(out,e) || !writeBytes(out,zipformat::descriptor(e.crc,e.size))) { ok=false; break; }
    offset+=header.size()+e.size+16;
  }
  uint32_t centralStart=offset;
  if (ok) for (const auto& e:entries) {
    auto central=zipformat::central(zipName(e),e.crc,e.size,e.offset);
    if (!writeBytes(out,central)) { ok=false; break; } offset+=central.size();
  }
  if (ok) ok=writeBytes(out,zipformat::end(entries.size(),offset-centralStart,centralStart));
  // The declared Content-Length makes an interrupted archive a failed download.
  out.stop(); lastResult=ok ? "Download completed. Originals retained." : "Download interrupted. Please retry.";
  Serial.println(lastResult);
}
// Retry AP startup independently of sensor acquisition. Never reset the MCU or
// disturb a running test because a station disconnects.
uint32_t wifiWaitStart=0, wifiAttempts=0;
void startNetwork() {
  if (accessPointOK || millis()-wifiWaitStart<2000) return;
  ++wifiAttempts;
  const IPAddress ip(192,168,4,1);
  bool ok=WiFi.mode(WIFI_AP) && WiFi.softAPConfig(ip,ip,IPAddress(255,255,255,0))
      && WiFi.softAP(SSID,PASSWORD,1,false,4);
  const uint32_t started=millis();
  while (ok && !WiFi.AP.started() && millis()-started<1000) delay(10);
  if (!ok || !WiFi.AP.started() || WiFi.softAPIP()!=ip || WiFi.softAPSSID()!=SSID) {
    Serial.printf("AP startup attempt %lu failed. Retrying in 2 s.\n",(unsigned long)wifiAttempts);
    WiFi.mode(WIFI_OFF);
    wifiWaitStart=millis();
    return;
  }
  WiFi.setSleep(false);
  server.begin();
  accessPointOK=true;
  lastRefresh=millis();
  Serial.printf("AP %s ready at http://192.168.4.1 on attempt %lu\n",SSID,(unsigned long)wifiAttempts);
}
void setup() {
  motor::begin();
  // No pull resistors or output drive while cameras boot or connect.
  pinMode(CAMERA1_TRIGGER_PIN,INPUT); pinMode(CAMERA2_TRIGGER_PIN,INPUT);
  idleTriggers();
  Serial.begin(115200);
  Serial.printf("ESP reset reason %d\n",(int)esp_reset_reason());
  dro::begin();
  loadcell::begin();
  if (prefs.begin("dic-controller",false)) {
    uint32_t previous=prefs.getUInt("session",0);
    if (previous!=UINT32_MAX) { sessionID=previous+1; sessionOK=prefs.putUInt("session",sessionID)==sizeof(uint32_t); }
    String selection=prefs.getString("selection","");
    int split=selection.indexOf(':');
    if (split==17) { currentTest=selection.substring(0,split); activeMask=selection.substring(split+1).toInt()&((1U<<CAMERA_COUNT)-1); }
    prefs.end();
  }
  server.on("/",HTTP_GET,[]{ server.sendHeader("Content-Encoding","gzip"); server.sendHeader("Cache-Control","no-store"); server.send_P(200,"text/html",reinterpret_cast<const char*>(WEB_INDEX),sizeof(WEB_INDEX)); });
  server.on("/styles.css",HTTP_GET,[]{ server.sendHeader("Content-Encoding","gzip"); server.sendHeader("Cache-Control","no-store"); server.send_P(200,"text/css",reinterpret_cast<const char*>(WEB_CSS),sizeof(WEB_CSS)); });
  server.on("/app.js",HTTP_GET,[]{ server.sendHeader("Content-Encoding","gzip"); server.sendHeader("Cache-Control","no-store"); server.send_P(200,"application/javascript",reinterpret_cast<const char*>(WEB_JS),sizeof(WEB_JS)); });
  server.on("/api/measurements", HTTP_GET, runlog::page);
  server.on("/api/live",HTTP_GET,[]{
    server.sendHeader("Cache-Control","no-store");
    server.send(200,"application/json",String("{\"loadcell\":")+loadcell::json()+",\"dro\":"+dro::json()+",\"motor\":"+motor::json()+",\"position_source\":"+jsonText(motor::pulseSource?"pulses":"dro")+"}");
  });
  server.on("/loadcell",HTTP_GET,[]{ server.sendHeader("Cache-Control","no-store"); server.send_P(200,"text/html",LOAD_CELL_PAGE); });
  server.on("/api/loadcell",HTTP_GET,[]{
    String body=loadcell::json(); body.remove(body.length()-1);
    body+=",\"profiles\":"+cells::json();
    body+=",\"test_busy\":"+String(loadcell::locked()?"true":"false")+"}";
    server.sendHeader("Cache-Control","no-store"); server.send(200,"application/json",body);
  });
  server.on("/api/loadcell/profile",HTTP_POST,loadcell::profiles);
  server.on("/api/loadcell/tare",HTTP_POST,[]{ loadcell::adjust(1); });
  server.on("/api/loadcell/calibrate",HTTP_POST,[]{ loadcell::adjust(2); });
  server.on("/api/loadcell.csv",HTTP_GET,loadcell::csv);
  server.on("/api/status",HTTP_GET,apiStatus);
  server.on("/api/run",HTTP_POST,startRun);
  server.on("/api/stop",HTTP_POST,[]{ stopRun("stopped"); server.send(runPhase=="error"?503:200,"text/plain",runPhase=="error"?lastResult:String("Test stopped.")); });
  server.on("/status",HTTP_GET,[]{
    String report = String("Controller: ") + (accessPointOK ? "online" : "Wi-Fi error")
      + "\nWi-Fi startup attempts: " + String(wifiAttempts) + "\nReset reason: " + String((int)esp_reset_reason())
      + "\nConnected Wi-Fi devices: " + String(WiFi.softAPgetStationNum())
      + "\nTrigger pulses sent: " + String(triggerCount) + "\n";
    if (CAMERA_COUNT == 0) report += "Cameras: not configured yet.\n";
    for (int cam=1;cam<=CAMERA_COUNT;cam++) { String body="error="+cameras[cam-1].error+"\n"; bool ok=cameras[cam-1].ready; report+="Camera "+String(cam)+": "+(ok ? "ready" : "unavailable")+"\n"; if (ok && !field(body,"error").isEmpty()) report+=field(body,"error")+"\n"; }
    server.sendHeader("Cache-Control","no-store"); server.send(200,"text/plain",report+"\n"+lastResult);
  });
  server.on("/capture",HTTP_POST,[]{ if (loadcell::busy() || runActive || runPreparing || captureBusy || manualCapturePending) { server.send(409,"text/plain","Test already running"); return; } manualCapturePending=true; server.send(202,"text/plain","Capture queued. Check /api/status for the saved image ID."); });
  server.on("/download-ready",HTTP_GET,[]{
    if (runActive || runPreparing || captureBusy || manualCapturePending) { server.send(409,"text/plain","Stop the test before downloading."); return; }
    std::vector<Entry> entries; String error;
    if (!listFiles(entries,error)) { server.send(503,"text/plain",error); return; }
    if (entries.empty()) { server.send(404,"text/plain","No saved images yet."); return; }
    server.send(200,"text/plain","Ready");
  });
  server.on("/download",HTTP_GET,download);
  wifiWaitStart=millis();
  Serial.println("HX711: DT GPIO6, SCK GPIO7 via level shifter. Open /loadcell for tare, mass calibration and CSV.");
  Serial.println("Waiting 2 seconds before Wi-Fi startup.");
  Serial.println("Open http://192.168.4.1 . Send c over serial to trigger. Camera triggers: GPIO4 -> camera 1 U0T/GPIO1; GPIO5 -> camera 2 U0T/GPIO1.");
}
void loop() {
  dro::report();
  loadcell::bootPreview();
  if (!accessPointOK) { startNetwork(); delay(2); return; }
  loadcell::persistCalibration();
  server.handleClient();
  prepareRunStep();
  if (runActive) {
    uint32_t now=millis();
    auto motion=motor::read();
    auto cell=loadcell::snapshot();
    if (cell.fault) { lastResult=cell.fault; stopRun("error"); }
    else if (motor::failed(motion)) { lastResult="Nano link lost or movement interrupted."; stopRun("error"); }
    else if (motion.frame.phase==wiremotion::DONE) stopRun("complete");
    else if (runEnabled && activeMask && static_cast<int32_t>(now-nextTrigger)>=0) {
      if (captureImages()) ++runPulses;
      else if (runActive) { runEnabled=false; lastResult="Image capture stopped. "+lastResult; }
      // Skip missed slots: never issue a burst to catch up after slow work.
      nextTrigger=runStart+((millis()-runStart)/runInterval+1)*runInterval;
    }
  }
  if (Serial.available() && Serial.read()=='c' && !loadcell::busy() && !runActive && !runPreparing && activeMask) manualCapturePending=true;
  if (manualCapturePending && !runActive && !runPreparing && !captureBusy) { manualCapturePending=false; captureImages(); }
  if (!runActive && !runPreparing && !captureBusy && millis()-lastRefresh>2500) {
    for (int cam=1;cam<=CAMERA_COUNT;cam++) { String body; ready(cam,body); }
    lastRefresh=millis();
  }
  delay(1);
}
