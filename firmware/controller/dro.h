#pragma once
#include <Arduino.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"

namespace dro {
constexpr int CLOCK_PIN = 8;
constexpr int DATA_PIN = 9;
constexpr uint32_t FRAME_GAP_US = 5000;
constexpr uint32_t STALE_US = 500000;

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
uint32_t lastEdge = 0, bits = 0, latest = 0, sampledAt = 0;
uint32_t edges = 0, frames = 0, rejected = 0;
uint16_t count = 0, lastBurst = 0;
int32_t zeroCounts = 0;
bool synchronized = false, haveReading = false, pendingZero = false;

inline int32_t ARDUINO_ISR_ATTR signedCounts(uint32_t word) {
  const int32_t magnitude = word & 0xFFFFF;
  return (word & (1UL << 20)) ? magnitude : -magnitude;
}

// The Nano reader synchronizes on the falling edge after a long HIGH, then
// samples the first 23 rising edges. An unused trailing clock is optional.
void ARDUINO_ISR_ATTR onClock() {
  const uint32_t pins = REG_READ(GPIO_IN_REG);
  const bool rising = pins & (1UL << CLOCK_PIN);
  const uint32_t now = micros();
  portENTER_CRITICAL_ISR(&lock);
  if (!rising && now - lastEdge > FRAME_GAP_US) {
    if (synchronized) {
      lastBurst = count;
      if (count < 23) ++rejected;
    }
    synchronized = true;
    count = 0;
    bits = 0;
  }
  if (rising) {
    ++edges;
    if (synchronized) {
      if (count < 23 && (pins & (1UL << DATA_PIN))) bits |= 1UL << count;
      if (count < UINT16_MAX) ++count;
      if (count == 23) {
        latest = bits;
        sampledAt = now;
        ++frames;
        haveReading = true;
        if (pendingZero) {
          zeroCounts = signedCounts(latest);
          pendingZero = false;
        }
      }
    }
  }
  lastEdge = now;
  portEXIT_CRITICAL_ISR(&lock);
}

void tareForStart() {
  portENTER_CRITICAL(&lock);
  pendingZero = !haveReading || micros() - sampledAt > STALE_US;
  if (!pendingZero) zeroCounts = signedCounts(latest);
  portEXIT_CRITICAL(&lock);
}

void begin() {
  pinMode(DATA_PIN, INPUT_PULLUP);
  pinMode(CLOCK_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(CLOCK_PIN), onClock, CHANGE);
}

struct Reading {
  uint32_t raw, total, bad, clocks;
  uint16_t burst;
  int32_t zero;
  bool fresh, waitingZero;
  float mm() const {
    return (signedCounts(raw) - zero) / 100.0f;
  }
};

Reading read() {
  portENTER_CRITICAL(&lock);
  if (haveReading && micros() - sampledAt > STALE_US) haveReading = false;
  Reading r{latest, frames, rejected, edges, lastBurst, zeroCounts, haveReading, pendingZero};
  portEXIT_CRITICAL(&lock);
  return r;
}

String json() {
  const Reading r = read();
  return String("{\"mm\":") + (r.fresh ? String(r.mm(), 2) : String("null"))
       + ",\"frames\":" + r.total + ",\"rejected\":" + r.bad + ",\"clock_edges\":" + r.clocks
       + ",\"last_burst_edges\":" + r.burst + ",\"waiting_zero\":" + (r.waitingZero ? "true" : "false") + "}";
}

void report() {
  static uint32_t lastReport = 0;
  if (millis() - lastReport < 500) return;
  lastReport = millis();
  const Reading r = read();
  if (r.fresh)
    Serial.printf("DRO %.2f mm  raw=%06lX  frames=%lu  rejected=%lu\n",
                  r.mm(), (unsigned long)r.raw, (unsigned long)r.total, (unsigned long)r.bad);
  else
    Serial.printf("DRO waiting for DRO frames  frames=%lu  rejected=%lu\n",
                  (unsigned long)r.total, (unsigned long)r.bad);
}
}
