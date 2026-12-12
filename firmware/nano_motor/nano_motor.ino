// Classic ATmega328P Nano, 16 MHz. Common cathode inputs, active-high pulses.
// DIR high = positive travel. EN low = normal drive, high = offline.
#include <util/atomic.h>
#include "motion_protocol.h"
using namespace wiremotion;
static_assert(F_CPU==16000000UL,"Select the 16 MHz classic Nano");
constexpr uint8_t pulseMask=_BV(PD2)|_BV(PD3), dirMask=_BV(PD4)|_BV(PD5);
constexpr uint8_t enableMask=_BV(PD6)|_BV(PD7);
constexpr uint32_t tickMilliHz=16000000UL;
volatile uint32_t accumulator=0, rate=0, remaining=0;
volatile int32_t leftCount=0,rightCount=0;
volatile int8_t increment=1;
volatile uint8_t phase=IDLE;
uint32_t runId=0,lastContact=0,lastStatus=0;
Parser parser;

// D8/D9/D10: jog up/down/speed. D12/D11: NC upper/lower to ground.
constexpr uint8_t upperPin=_BV(PB4), lowerPin=_BV(PB3);
// A0 (PC0): normally closed software stop contact to ground.
bool stopOpen() {
  return PINC & _BV(PC0);
}
bool travelBlocked(int8_t direction) {
  const uint8_t pins=PINB;
  return stopOpen() || (pins & (direction>0 ? upperPin : lowerPin));
}
uint8_t panelInputs() {
  const uint8_t pins=PINB;
  // UART bits: jog up/down, upper/lower, stop, speed.
  uint8_t flags=(~pins) & 3;
  if (pins & upperPin) flags |= _BV(2);
  if (pins & lowerPin) flags |= _BV(3);
  if (stopOpen()) flags |= _BV(4);
  if (!(pins & _BV(PB2))) flags |= _BV(5);
  return flags;
}

ISR(TIMER1_COMPA_vect) {
  PORTD &= ~pulseMask;
  if (phase!=MOVING) return;
  if (travelBlocked(increment)) {
    phase=HALTED;
    return;
  }
  accumulator+=rate;
  if (accumulator<tickMilliHz) return;
  accumulator-=tickMilliHz;
  PORTD |= pulseMask;
  leftCount+=increment;
  rightCount+=increment;
  if (--remaining==0) phase=DONE;
}

void publish() {
  Frame f;
  f.type=STATUS; f.id=runId;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    f.phase=phase; f.a=leftCount; f.b=rightCount;
  }
  f.stamp=millis();
  send(Serial,f);
  Frame panel;
  panel.type=PANEL_INPUTS;
  panel.a=panelInputs();
  send(Serial,panel);
  lastStatus=f.stamp;
}
void receiveCommand(const wiremotion::Frame& f) {
  if (!f.id) return;
  if (f.type==START && phase!=MOVING && f.id!=runId) {
    if (!f.a || f.a>6400000L || f.a< -6400000L || f.b<=0 || uint32_t(f.b)>MAX_RATE_MILLIHZ) return;
    runId=f.id; lastContact=millis();
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
      if (f.a>0) PORTD |= dirMask; else PORTD &= ~dirMask;
      increment=f.a>0?1:-1;
      remaining=abs(f.a); rate=f.b; accumulator=0;
      leftCount=0; rightCount=0; phase=travelBlocked(increment)?HALTED:MOVING;
    }
    publish();
  } else if (f.id==runId) {
    if (f.type==HEARTBEAT) lastContact=millis();
    if (f.type==STOP) {
      ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { if (phase==MOVING) phase=HALTED; }
      publish();
    }
  }
}
void setup() {
  PORTD &= ~(pulseMask|dirMask|enableMask);
  DDRD |= pulseMask|dirMask|enableMask;
  for (uint8_t pin=8;pin<=12;++pin) pinMode(pin,INPUT_PULLUP);
  pinMode(A0,INPUT_PULLUP);
  Serial.begin(115200);
  TCCR1A=0; TCCR1B=0; TCNT1=0; OCR1A=999;
  TIFR1=_BV(OCF1A); TIMSK1=_BV(OCIE1A);
  TCCR1B=_BV(WGM12)|_BV(CS10);
}
void loop() {
  Frame f;
  while (Serial.available()) if (parser.push(Serial.read(),f)) receiveCommand(f);
  if (phase==MOVING && millis()-lastContact>=LEASE_MS) {
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { if (phase==MOVING) phase=LINK_LOST; }
  }
  if (millis()-lastStatus>=20) publish();
}
