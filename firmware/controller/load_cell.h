#pragma once
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

// GPIO4/5 remain exclusively assigned to camera triggers.
namespace loadcell {
constexpr int DATA_PIN=6, CLOCK_PIN=7;
constexpr size_t CAPACITY=3000; // Rolling ~5 minutes at 10 SPS, RAM only.
struct Sample { uint32_t ms; int32_t raw; };
struct State {
  bool started=false, seen=false, tared=false;
  int32_t raw=0;
  uint32_t ms=0, total=0, overwritten=0;
  double zero=0, countsPerN=0;
  int operation=0, collected=0; // 1=tare, 2=calibrate
  int64_t sum=0;
  double referenceN=0;
  uint32_t operationStart=0;
  const char* message="Starting HX711";
};
State state;
Sample samples[CAPACITY];
size_t head=0, count=0;
SemaphoreHandle_t mutex=nullptr;
portMUX_TYPE clockMux=portMUX_INITIALIZER_UNLOCKED;

double magnitudeN(double net,double factor) { return fabs(net/factor); }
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
      if (state.operation) {
        if (saturated(raw)) {
          state.operation=0; state.message="ADC saturated; adjustment cancelled";
        } else {
          state.sum+=raw;
          if (++state.collected==20) {
            double mean=(double)state.sum/20;
            if (state.operation==1) {
              state.zero=mean; state.tared=true;
              state.message="Tare complete (20 samples); log cleared"; clearLog();
            } else if (fabs(mean-state.zero)<100) {
              state.message="Signal change too small; calibration unchanged";
            } else {
              double factor=(mean-state.zero)/state.referenceN;
              if (isfinite(factor) && fabs(factor)>1e-12) {
                state.countsPerN=factor;
                state.message="Calibration complete; log cleared"; clearLog();
              } else state.message="Invalid calibration; unchanged";
            }
            state.operation=0;
          }
        }
      }
      const bool usable = state.tared && state.countsPerN != 0 && !saturated(raw);
      const float force = usable ? magnitudeN(raw-state.zero,state.countsPerN) : 0;
      runlog::append(now,raw,usable,force,dro::read());
      samples[head]={now,raw}; head=(head+1)%CAPACITY;
      if (count<CAPACITY) ++count; else ++state.overwritten;
      xSemaphoreGive(mutex);
    }
    xSemaphoreTake(mutex,portMAX_DELAY);
    if (state.operation && millis()-state.operationStart>5000) {
      state.operation=0; state.message="Adjustment timed out; check HX711 wiring";
    }
    xSemaphoreGive(mutex);
    vTaskDelay(1);
  }
}
void begin() {
  mutex=xSemaphoreCreateMutex(); if (!mutex) return;
  pinMode(DATA_PIN,INPUT_PULLUP);
  digitalWrite(CLOCK_PIN,LOW); pinMode(CLOCK_PIN,OUTPUT);
  // Higher than loopTask, sleeps between polls; independent of camera HTTP waits.
  BaseType_t ok=xTaskCreatePinnedToCore(sampleTask,"hx711",3072,nullptr,2,nullptr,1);
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.started=ok==pdPASS;
  state.message=state.started?"Waiting for HX711":"Could not start sampling task";
  xSemaphoreGive(mutex);
}
String json() {
  State s=snapshot(); bool valid=fresh(s) && !saturated(s.raw);
  String out="{\"available\":"+String(fresh(s)?"true":"false")
    +",\"saturated\":"+String(s.seen&&saturated(s.raw)?"true":"false")
    +",\"tared\":"+String(s.tared?"true":"false")
    +",\"calibrated\":"+String(s.countsPerN!=0?"true":"false")
    +",\"busy\":"+String(s.operation?"true":"false")
    +",\"raw_counts\":"+(s.seen?String(s.raw):String("null"))
    +",\"sample_ms\":"+(s.seen?String(s.ms):String("null"))
    +",\"net_counts\":"+(valid&&s.tared?String(s.raw-s.zero,2):String("null"))
    +",\"force_n\":"+(valid&&s.tared&&s.countsPerN!=0?String(magnitudeN(s.raw-s.zero,s.countsPerN),6):String("null"))
    +",\"zero_counts\":"+String(s.zero,3)+",\"counts_per_n\":"+String(s.countsPerN,6)
    +",\"samples\":"+String(s.total)+",\"overwritten\":"+String(s.overwritten)
    +",\"message\":\""+s.message+"\"}";
  return out;
}
bool busy() { return snapshot().operation!=0; }
bool locked() { return runActive || runPreparing || captureBusy || manualCapturePending; }
void adjust(int operation) {
  if (locked()) { server.send(409,"text/plain","Stop camera/test activity before adjusting the load cell."); return; }
  State s=snapshot();
  if (!fresh(s)||saturated(s.raw)) { server.send(503,"text/plain","No valid fresh HX711 reading."); return; }
  if (s.operation) { server.send(409,"text/plain","Adjustment already in progress."); return; }
  double force=0;
  if (operation==2) {
    if (!s.tared) { server.send(409,"text/plain","Tare unloaded first."); return; }
    bool massInput=server.hasArg("mass_kg");
    String arg=server.arg(massInput?"mass_kg":"force_n"); arg.trim(); char* end;
    force=fabs(strtod(arg.c_str(),&end))*(massInput?9.80665:1.0);
    if (arg.isEmpty()||*end||!isfinite(force)||force==0||fabs(force)>1e6||fabs(force)<1e-6) {
      server.send(400,"text/plain","Enter a valid nonzero reference load."); return;
    }
  }
  xSemaphoreTake(mutex,portMAX_DELAY);
  state.operation=operation; state.collected=0; state.sum=0;
  state.referenceN=force; state.operationStart=millis();
  state.message=operation==1?"Taring: keep unloaded and still":"Calibrating: hold the reference force steady";
  xSemaphoreGive(mutex);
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
  String block="# Rolling HX711 log; not a complete synchronized camera test record\n# zero_counts,"+String(s.zero,3)
    +"\n# counts_per_n,"+String(s.countsPerN,6)+"\n# overwritten_samples,"+String(s.overwritten)
    +"\ntime_ms,raw_counts,net_counts,force_n,status\n";
  for (size_t i=0;i<n && server.client().connected();i++) {
    const auto& p=copy[i]; bool sat=saturated(p.raw);
    block+=String(p.ms)+","+String(p.raw)+","+(s.tared?String(p.raw-s.zero,2):String(""))+",";
    if (s.tared&&s.countsPerN!=0&&!sat) block+=String(magnitudeN(p.raw-s.zero,s.countsPerN),6);
    block+=String(",")+(sat?"SATURATED":!s.tared?"UNTARED":s.countsPerN==0?"UNCALIBRATED":"OK")+"\n";
    if (block.length()>1800) { server.sendContent(block); block=""; }
  }
  if (block.length()) server.sendContent(block);
  server.sendContent(""); free(copy);
}
} // namespace loadcell
