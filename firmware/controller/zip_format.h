#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

// ZIP store method with data descriptors: JPEGs are already compressed.
namespace zipformat {
inline void u16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(v); b.push_back(v >> 8); }
inline void u32(std::vector<uint8_t>& b, uint32_t v) { u16(b, v); u16(b, v >> 16); }
inline void name(std::vector<uint8_t>& b, const std::string& n) { b.insert(b.end(), n.begin(), n.end()); }
inline uint32_t crcUpdate(uint32_t crc, const uint8_t *p, size_t n) {
  while (n--) { crc ^= *p++; for (int i=0;i<8;i++) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1))); }
  return crc;
}
inline std::vector<uint8_t> local(const std::string& n) {
  std::vector<uint8_t> b;
  u32(b,0x04034b50); u16(b,20); u16(b,8); u16(b,0); u16(b,0); u16(b,33);
  u32(b,0); u32(b,0); u32(b,0); u16(b,n.size()); u16(b,0); name(b,n); return b;
}
inline std::vector<uint8_t> descriptor(uint32_t crc, uint32_t size) {
  std::vector<uint8_t> b; u32(b,0x08074b50); u32(b,crc); u32(b,size); u32(b,size); return b;
}
inline std::vector<uint8_t> central(const std::string& n, uint32_t crc, uint32_t size, uint32_t offset) {
  std::vector<uint8_t> b;
  u32(b,0x02014b50); u16(b,20); u16(b,20); u16(b,8); u16(b,0); u16(b,0); u16(b,33);
  u32(b,crc); u32(b,size); u32(b,size); u16(b,n.size()); u16(b,0); u16(b,0);
  u16(b,0); u16(b,0); u32(b,0); u32(b,offset); name(b,n); return b;
}
inline std::vector<uint8_t> end(uint16_t count, uint32_t size, uint32_t offset) {
  std::vector<uint8_t> b; u32(b,0x06054b50); u16(b,0); u16(b,0); u16(b,count); u16(b,count);
  u32(b,size); u32(b,offset); u16(b,0); return b;
}
}
