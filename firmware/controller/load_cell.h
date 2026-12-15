#pragma once
#include <math.h>
#include "cell_profiles.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

// GPIO4/5 remain exclusively assigned to camera triggers.
namespace loadcell {
// Provisional bench tolerance in ADC counts. Observed unloaded spans were 121 and 168.
constexpr int MAX_ZERO_SPAN=500;
constexpr int DATA_PIN=6, CLOCK_PIN=7;
constexpr size_t CAPACITY=3000; // Rolling ~5 minutes at 10 SPS, RAM only.
struct Sample { uint32_t ms; int32_t raw; };
struct State {
  bool started=false, seen=false, tared=false;
  int32_t raw=0;
  uint32_t ms=0, total=0, overwritten=0;
  double zero=0, countsPerN=0;
  const forcecurve::Curve* curve=nullptr;
  uint32_t preview=0;
  int operation=0, collected=0; // 1=tare, 2=calibrate, 3=awaiting NVS write
  int64_t sum=0;
  int32_t low=0, high=0;
  double pendingFactor=0, limit=0;
  bool armed=false;
  const char* fault=nullptr;
  double referenceN=0;
  uint32_t operationStart=0;
  const char* message="Starting HX711";
};
State state;
Sample samples[CAPACITY];
size_t head=0, count=0;
SemaphoreHandle_t mutex=nullptr;
portMUX_TYPE clockMux=portMUX_INITIALIZER_UNLOCKED;

double magnitudeN(double net,const State& s) {
  return forcecurve::newtons(net,s.countsPerN,s.curve);
}
bool saturated(int32_t raw) { return raw==8388607 || raw==-8388608; }
State snapshot() {
  if (!mutex) return State{};
  xSemaphoreTake(mutex,portMAX_DELAY); State s=state; xSemaphoreGive(mutex); return s;
}
bool fresh(const State& s) { return s.started && s.seen && millis()-s.ms<1500; }
void clearLog() { head=count=0; state.overwritten=0; }
int32_t readRaw() {
  uint32_t bits=0;
  for (int i=0;i<25;i++) {
    // Prevent an interrupt extending SCK HIGH past HX711's power-down threshold.
    portENTER_CRITICAL(&clockMux);
    gpio_set_level((gpio_num_t)CLOCK_PIN,1);
    delayMicroseconds(5); // Allow the MOSFET level-shifter pull-up edge to settle.
    if (i<24) bits=(bits<<1)|gpio_get_level((gpio_num_t)DATA_PIN);
    gpio_set_level((gpio_num_t)CLOCK_PIN,0);
    portEXIT_CRITICAL(&clockMux);
    delayMicroseconds(5);
  }
  return (bits&0x800000) ? (int32_t)bits-16777216 : (int32_t)bits;
}
void sampleTask(void*) {
  // Reset to A/128 once. Ordinary reads always use 25 pulses.
  gpio_set_level((gpio_num_t)CLOCK_PIN,1); delayMicroseconds(80);
  gpio_set_level((gpio_num_t)CLOCK_PIN,0);
  for (;;) {
    if (!gpio_get_level((gpio_num_t)DATA_PIN)) {
      int32_t raw=readRaw(); uint32_t now=millis();
      xSemaphoreTake(mutex,portMAX_DELAY);
      state.seen=true; state.ms=now; state.raw=raw; ++state.total;
      if (state.operation==1 || state.operation==2) {
        if (saturated(raw) || raw==0 || millis()-state.operationStart>5000) {
          state.operation=0; state.message="Invalid or late sample. Adjustment cancelled";
        } else {
          if (!state.collected || raw<state.low) state.low=raw;
          if (!state.collected || raw>state.high) state.high=raw;
          state.sum+=raw;
          if (++state.collected==20) {
            double mean=(double)state.sum/20;
            if (state.high-state.low>MAX_ZERO_SPAN) {
              state.message="Unstable readings. Keep the fixture still and retry.";
            } else if (state.operation==1) {
              state.zero=mean; state.tared=true;
              state.message="Tare complete (20 samples); log cleared"; clearLog();
            } else if (fabs(mean-state.zero)<100) {
              state.message="Signal change too small; calibration unchanged";
            } else {
              double factor=(mean-state.zero)/state.referenceN;
              if (isfinite(factor) && fabs(factor)>1e-12) {
                state.pendingFactor=factor;
                state.message="Saving calibration…";
              } else state.message="Invalid calibration; unchanged";
            }
            state.operation=state.pendingFactor ? 3 : 0;
          }
        }
      }
      const bool usable = state.tared && state.countsPerN != 0 && !saturated(raw);
      const float force = usable ? magnitudeN(raw-state.zero,state) : 0;
      if (state.armed && !state.fault) {
        if (!usable || !raw) state.fault="Load cell signal lost or invalid.";
        else if (force>=state.limit) state.fault="Load cell force limit reached.";
      }
      runlog::append(now,raw,usable,force,dro::read());
      samples[head]={now,raw}; head=(head+1)%CAPACITY;
      if (count<CAPACITY) ++count; else ++state.overwritten;
      xSemaphoreGive(mutex);
    }
    xSemaphoreTake(mutex,portMAX_DELAY);
    if (state.armed && !state.fault && millis()-state.ms>500) state.fault="Load cell timed out.";
    if ((state.operation==1 || state.operation==2) && millis()-state.operationStart>5000) {
      state.operation=0; state.message="Adjustment timed out; check HX711 wiring";
    }
    const bool trip=state.armed && state.fault;
    xSemaphoreGive(mutex);
    // Do not wait for HTTP or camera storage. Revoke the lease and send STOP
    // once, then the controller loop handles acknowledgement and reporting.
    if (trip) {
      portENTER_CRITICAL(&motor::lock);
      uint32_t id=motor::leaseId;
      motor::leaseId=0;
      portEXIT_CRITICAL(&motor::lock);
      if (id) motor::transmit(wiremotion::STOP,id);
    }
    vTaskDelay(1);
  }
}
void begin() {
  cells::begin();
  mutex=xSemaphoreCreateMutex(); if (!mutex) return;
  pinMode(DATA_PIN,INPUT_PULLUP);
  digitalWrite(CLOCK_PIN,LOW); pinMode(CLOCK_PIN,OUTPUT);
  // Higher than loopTask, sleeps between polls; independent of camera HTTP waits.
  BaseType_t ok=xTaskCreatePinnedToCore(sampleTask,"hx711",4096,nullptr,2,nullptr,1);
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.started=ok==pdPASS;
  state.message=state.started?"Waiting for HX711":"Could not start sampling task";
  xSemaphoreGive(mutex);
}
String json() {
  State s=snapshot(); bool valid=fresh(s) && s.raw && !saturated(s.raw);
  bool display=s.tared || (s.countsPerN && !s.operation);
  String out="{\"available\":"+String(fresh(s)?"true":"false")
    +",\"preview\":"+String(s.preview)+",\"lab\":"+String(s.curve?"true":"false")
    +",\"profile\":"+String(cells::selected?cells::selected->id:0)
    +",\"saturated\":"+String(s.seen&&saturated(s.raw)?"true":"false")
    +",\"tared\":"+String(s.tared?"true":"false")
    +",\"calibrated\":"+String(s.countsPerN!=0?"true":"false")
    +",\"busy\":"+String(s.operation?"true":"false")
    +",\"raw_counts\":"+(s.seen?String(s.raw):String("null"))
    +",\"sample_ms\":"+(s.seen?String(s.ms):String("null"))
    +",\"net_counts\":"+(valid&&display?String(s.raw-s.zero,2):String("null"))
    +",\"force_n\":"+(valid&&display&&s.countsPerN!=0?String(magnitudeN(s.raw-s.zero,s),6):String("null"))
    +",\"zero_counts\":"+String(s.zero,3)+",\"counts_per_n\":"+String(s.countsPerN,6)
    +",\"samples\":"+String(s.total)+",\"overwritten\":"+String(s.overwritten)
    +",\"message\":\""+s.message+"\"}";
  return out;
}
bool busy() { return snapshot().operation!=0; }
bool locked() { return runActive || runPreparing || captureBusy || manualCapturePending; }
// A preview never authorizes motion. Only an explicit dropdown selection
// sets cells::selected. Never change the profile while a load is applied.
bool previewPending=true;
void selectCell(cells::Profile* p,bool preview=false) {
  previewPending=false;
  cells::selected=preview ? nullptr : p;
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.preview=preview && p?p->id:0;
  state.countsPerN=p?p->factor:0;
  state.curve=p?cells::curve(*p):nullptr;
  state.limit=p?p->limit:0;
  state.zero=p?p->baseline:0;
  state.tared=false;
  state.message=!p || !p->factor?"Select a calibrated cell":"Using saved unloaded baseline";
  clearLog();
  xSemaphoreGive(mutex);
}
void bootPreview() {
  if (!previewPending || !mutex || locked() || !cells::available) return;
  xSemaphoreTake(mutex,portMAX_DELAY);
  if (count<20 || !fresh(state) || state.operation) { xSemaphoreGive(mutex); return; }
  int32_t lo=state.raw,hi=state.raw;
  double mean=0;
  for (size_t i=1;i<=20;i++) {
    int32_t v=samples[(head+CAPACITY-i)%CAPACITY].raw;
    if (!v || saturated(v)) { xSemaphoreGive(mutex); return; }
    lo=min(lo,v); hi=max(hi,v); mean+=v;
  }
  xSemaphoreGive(mutex);
  if (hi-lo>MAX_ZERO_SPAN) return;
  mean/=20;
  cells::Profile* match=nullptr;
  for (auto& p:cells::catalog.slots) {
    if (!p.id || !p.factor || !cells::plausible(p,mean)) continue;
    if (match) return;
    match=&p;
  }
  if (match) selectCell(match,true);
}
void profiles() {
  using namespace cells;
  auto error=[](const char* m){server.send(409,"text/plain",m);};
  if (!mutex || !available) return error("Load cell storage unavailable.");
  if (locked() || busy()) return error("Finish the current operation first.");
  String action=server.arg("action");
  Profile* p=find(server.arg("cell"));
  if (action=="add" && p) return error("Invalid new profile.");
  if (action!="add" && !p) return error("Select a saved profile.");
  if (action=="select") {
    State s=snapshot();
    if (p->factor && (!fresh(s) || !s.raw || saturated(s.raw))) return error("Check the HX711 signal.");
    if (!plausible(*p,s.raw)) return error("Wrong load cell or preload. Unload the fixture and check the dropdown.");
    selectCell(p);
  } else {
    Catalog next=catalog;
    size_t i=0;
    if (p) i=p-catalog.slots;
    else while (i<8 && next.slots[i].id) ++i;
    if (i==8) return error("All eight profile slots are in use.");
    Profile& item=next.slots[i];
    if (action=="delete") item=Profile{};
    else if (action=="edit" || action=="add") {
      String name=server.arg("name"); name.trim();
      double kg,limit;
      if (name.isEmpty() || name.length()>=sizeof item.name || !number("kg",kg) ||
          !number("limit",limit) || limit>kg*9.80665+1e-8 || limit>20000)
        return error("Check the name, capacity and force limit.");
      for (auto& other:catalog.slots)
        if (&other!=p && other.id && name.equalsIgnoreCase(other.name)) return error("Choose a unique name.");
      if (fabs(kg-item.kg)>1e-8) item=Profile{};
      item.kg=kg; item.limit=limit; item.id=next.next++;
      name.toCharArray(item.name,sizeof item.name);
    } else return error("Unknown profile action.");
    if (!save(next)) return error("Profile could not be saved.");
    if (action!="delete") selectCell(&catalog.slots[i]);
    else if (selected==p || snapshot().preview==server.arg("cell").toInt()) selectCell(nullptr);
  }
  server.send(200,"text/plain","Profile updated.");
}
String calibrationDate;
// Flash writes stay off the high-priority HX711 sampling task.
void persistCalibration() {
  State s=snapshot();
  if (s.operation!=3) return;
  cells::Catalog next=cells::catalog;
  auto& p=next.slots[cells::selected-cells::catalog.slots];
  p.factor=s.pendingFactor; p.baseline=s.zero; p.id=next.next++;
  calibrationDate.toCharArray(p.date,sizeof p.date);
  bool saved=cells::save(next);
  xSemaphoreTake(mutex,portMAX_DELAY);
  if (saved) {
    state.countsPerN=s.pendingFactor; state.curve=nullptr; clearLog();
    state.message="Calibration saved on controller";
  } else state.message="Save failed. Previous calibration retained.";
  state.pendingFactor=0; state.operation=0;
  xSemaphoreGive(mutex);
}
void collect(int operation,double force) {
  xSemaphoreTake(mutex,portMAX_DELAY);
  if (operation==1) state.tared=false;
  state.operation=operation; state.collected=0; state.sum=0;
  state.referenceN=force; state.operationStart=millis();
  state.message=operation==1?"Taring, keep unloaded and still":"Calibrating, hold the reference steady";
  xSemaphoreGive(mutex);
}
void disarm() {
  if (!mutex) return;
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.armed=false; state.fault=nullptr;
  if (runPreparing && state.operation==1) { state.operation=0; state.message="Tare cancelled"; }
  xSemaphoreGive(mutex);
}
bool arm() {
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.armed=state.tared && state.countsPerN && state.limit>0 && fresh(state)
    && millis()-state.ms<500 && state.raw && !saturated(state.raw)
    && fabs(state.raw-state.zero)<=MAX_ZERO_SPAN && magnitudeN(state.raw-state.zero,state)<state.limit;
  bool ok=state.armed;
  xSemaphoreGive(mutex);
  return ok;
}
void adjust(int operation) {
  if (locked()) { server.send(409,"text/plain","Stop camera/test activity before adjusting the load cell."); return; }
  State s=snapshot();
  if (!fresh(s)||saturated(s.raw)) { server.send(503,"text/plain","No valid fresh HX711 reading."); return; }
  if (!cells::matches()) { server.send(409,"text/plain","Verify the selected profile and retry."); return; }
  if (operation==1 && !cells::plausible(*cells::selected,s.raw)) {
    server.send(409,"text/plain","Wrong load cell or preload. Check the installed cell."); return;
  }
  if (s.operation) { server.send(409,"text/plain","Adjustment already in progress."); return; }
  double force=0;
  if (operation==2) {
    calibrationDate=server.arg("date");
    if (calibrationDate.length()!=10) { server.send(400,"text/plain","Enter the calibration date."); return; }
    if (!s.tared) { server.send(409,"text/plain","Tare unloaded first."); return; }
    bool massInput=server.hasArg("mass_kg");
    String arg=server.arg(massInput?"mass_kg":"force_n"); arg.trim(); char* end;
    force=fabs(strtod(arg.c_str(),&end))*(massInput?9.80665:1.0);
    if (arg.isEmpty()||*end||!isfinite(force)||force==0||force>cells::selected->limit||fabs(force)<1e-6) {
      server.send(400,"text/plain","Enter a nonzero reference within the force limit."); return;
    }
  }
  collect(operation,force);
  server.send(202,"text/plain","Collecting 20 samples (about 2 seconds at 10 Hz).");
}
void csv() {
  if (locked()||busy()) { server.send(409,"text/plain","Stop the test and finish adjustment before downloading."); return; }
  if (!mutex) { server.send(503,"text/plain","Sampler unavailable."); return; }
  Sample* copy=(Sample*)malloc(sizeof(samples));
  if (!copy) { server.send(503,"text/plain","Not enough memory for CSV snapshot."); return; }
  State s; size_t n;
  xSemaphoreTake(mutex,portMAX_DELAY);
  s=state; n=count;
  for (size_t i=0;i<n;i++) copy[i]=samples[(head+CAPACITY-count+i)%CAPACITY];
  xSemaphoreGive(mutex);
  server.sendHeader("Content-Disposition","attachment; filename=loadcell.csv");
  server.sendHeader("Cache-Control","no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN); server.send(200,"text/csv","");
  bool display=s.tared || s.countsPerN;
  String block="# Rolling HX711 log; not a complete synchronized camera test record\n# zero_counts,"+String(s.zero,3)
    +"\n# force_model,"+String(s.curve?"compression_lab_v1":"linear")+"\n# counts_per_n,"+String(s.countsPerN,6)+"\n# overwritten_samples,"+String(s.overwritten)
    +"\ntime_ms,raw_counts,net_counts,force_n,status\n";
  for (size_t i=0;i<n && server.client().connected();i++) {
    const auto& p=copy[i]; bool sat=saturated(p.raw);
    block+=String(p.ms)+","+String(p.raw)+","+(display?String(p.raw-s.zero,2):String(""))+",";
    if (display&&s.countsPerN!=0&&!sat&&p.raw) block+=String(magnitudeN(p.raw-s.zero,s),6);
    block+=String(",")+(sat?"SATURATED":!p.raw?"INVALID":!display?"UNTARED":s.countsPerN==0?"UNCALIBRATED":s.tared?"OK":"SAVED_ZERO")+"\n";
    if (block.length()>1800) { server.sendContent(block); block=""; }
  }
  if (block.length()) server.sendContent(block);
  server.sendContent(""); free(copy);
}
} // namespace loadcell
