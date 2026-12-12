#pragma once
#include "motion_protocol.h"

namespace motor {
using namespace wiremotion;
HardwareSerial port(1);
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
struct Reading {
  Frame frame;
  uint32_t received=0;
  bool seen=false;
  bool fresh() const { return seen && millis()-received<250; }
  float mm() const { return (frame.a+frame.b)/(2.0f*STEPS_PER_MM); }
};
Reading latest;
uint8_t panelMask=0;
uint32_t panelReceived=0;
bool panelSeen=false;
uint32_t leaseId=0, expected=0;
bool fault=false;
int32_t target=0,rate=0;
bool pulseSource=false; // Written by web task, copied into the log at run start.
Reading read() {
  portENTER_CRITICAL(&lock);
  Reading result=latest;
  portEXIT_CRITICAL(&lock);
  return result;
}
void transmit(uint8_t type,uint32_t id,int32_t a=0,int32_t b=0) {
  Frame f;
  f.type=type; f.id=id; f.a=a; f.b=b;
  send(port,f); // HardwareSerial writes a whole buffer under its TX mutex.
}
void task(void*) {
  Parser parser;
  uint32_t lastBeat=0;
  for (;;) {
    Frame f;
    while (port.available()) {
      if (!parser.push(port.read(),f)) continue;
      if (f.type==PANEL_INPUTS) {
        portENTER_CRITICAL(&lock);
        panelMask=uint8_t(f.a); panelReceived=millis(); panelSeen=true;
        portEXIT_CRITICAL(&lock);
        continue;
      }
      if (f.type!=wiremotion::STATUS || f.phase>LINK_LOST) continue;
      portENTER_CRITICAL(&lock);
      latest={f,millis(),true};
      portEXIT_CRITICAL(&lock);
    }
    portENTER_CRITICAL(&lock);
    uint32_t id=leaseId;
    if (id && (!latest.fresh() || latest.frame.id!=id)) {
      fault=true; leaseId=0; id=0;
    }
    portEXIT_CRITICAL(&lock);
    if (id && millis()-lastBeat>=75) {
      transmit(HEARTBEAT,id); lastBeat=millis();
    }
    vTaskDelay(1);
  }
}
void begin() {
  port.begin(115200,SERIAL_8N1,11,10); // RX, TX
  xTaskCreate(task,"motor-uart",3072,nullptr,2,nullptr);
}
bool available() {
  Reading r=read();
  return r.fresh() && r.frame.phase!=MOVING;
}
bool start() {
  if (!available()) return false;
  do { expected=esp_random(); } while (!expected || expected==read().frame.id);
  transmit(START,expected,target,rate);
  uint32_t sent=millis();
  do {
    Reading r=read();
    if (r.fresh() && r.frame.id==expected && (r.frame.phase==MOVING || r.frame.phase==DONE)) {
      portENTER_CRITICAL(&lock);
      leaseId=expected; fault=false;
      portEXIT_CRITICAL(&lock);
      return true;
    }
    delay(1);
  } while (millis()-sent<200);
  transmit(STOP,expected);
  return false;
}
bool finish(bool cancel) {
  portENTER_CRITICAL(&lock);
  leaseId=0;
  portEXIT_CRITICAL(&lock);
  if (!cancel || !expected) return true;
  const uint32_t sent=millis();
  do {
    transmit(STOP,expected);
    delay(10);
    Reading r=read();
    if (r.fresh() && r.frame.id==expected &&
        (r.frame.phase==HALTED || r.frame.phase==DONE || r.frame.phase==LINK_LOST)) return true;
  } while (millis()-sent<200);
  return false;
}
bool failed(const Reading& r) {
  portENTER_CRITICAL(&lock);
  bool lost=fault;
  portEXIT_CRITICAL(&lock);
  return lost || !r.fresh() || r.frame.id!=expected ||
    (r.frame.phase!=MOVING && r.frame.phase!=DONE);
}
String json() {
  Reading r=read();
  bool valid=r.fresh() && (!expected || r.frame.id==expected);
  String out=String("{\"online\":")+(r.fresh()?"true":"false")+",\"mm\":"+(valid?String(r.mm(),5):String("null"));
  portENTER_CRITICAL(&lock);
  int inputs=(panelSeen && millis()-panelReceived<250 && r.fresh())?panelMask:-1;
  portEXIT_CRITICAL(&lock);
  out+=",\"inputs\":";
  out+=(inputs>=0?String(inputs):String("null"));
  return out+",\"left\":"+String(r.frame.a)+",\"right\":"+String(r.frame.b)+",\"stamp_ms\":"+String(r.frame.stamp)+"}";
}
}
