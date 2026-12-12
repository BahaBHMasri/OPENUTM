#pragma once
#include <Arduino.h>
#include <string.h>

// Both boards are little-endian. All multibyte wire fields have fixed widths.
namespace wiremotion {
enum Type : uint8_t { START=1, STOP, HEARTBEAT, STATUS, PANEL_INPUTS };
enum Phase : uint8_t { IDLE, MOVING, DONE, HALTED, LINK_LOST };
constexpr uint32_t STEPS_PER_MM = 6400;
constexpr uint32_t MAX_RATE_MILLIHZ = 7500000;
constexpr uint32_t LEASE_MS = 500;
struct __attribute__((packed)) Frame {
  uint8_t sync=0xB7, type=0, phase=0;
  uint32_t id=0;
  int32_t a=0, b=0; // START: signed steps, millihertz. STATUS: signed L/R steps.
  uint32_t stamp=0;
  uint16_t crc=0;
};
static_assert(sizeof(Frame)==21,"UART frame layout");
inline uint16_t checksum(const Frame& f) {
  const uint8_t* p=reinterpret_cast<const uint8_t*>(&f);
  uint16_t crc=0xffff;
  for (size_t i=0;i<sizeof(Frame)-2;++i) {
    crc ^= uint16_t(p[i])<<8;
    for (uint8_t bit=0;bit<8;++bit) crc=(crc&0x8000)?(crc<<1)^0x1021:crc<<1;
  }
  return crc;
}
inline void send(HardwareSerial& port, Frame frame) {
  frame.crc=checksum(frame);
  port.write(reinterpret_cast<const uint8_t*>(&frame),sizeof(frame));
}
class Parser {
  uint8_t bytes[sizeof(Frame)], used=0;
public:
  bool push(uint8_t byte, Frame& frame) {
    if (!used && byte!=0xB7) return false;
    bytes[used++]=byte;
    if (used<sizeof(Frame)) return false;
    memcpy(&frame,bytes,sizeof(frame));
    if (frame.crc==checksum(frame)) { used=0; return true; }
    uint8_t skip=1;
    while (skip<used && bytes[skip]!=0xB7) ++skip;
    used-=skip;
    memmove(bytes,bytes+skip,used);
    return false;
  }
};
}
