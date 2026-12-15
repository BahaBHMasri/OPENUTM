#pragma once
#include <Preferences.h>
#include "force_curve.h"
String jsonText(const String&);

namespace cells {
// A single versioned NVS entry keeps each save atomic. Only loopTask touches it.
struct Profile {
  double kg=0, limit=0, factor=0, baseline=0;
  uint32_t id=0;
  char name[49]={}, date[11]={};
};
struct Catalog {
  uint32_t version=1, next=3;
  Profile slots[8];
};
Catalog catalog;
Profile *selected=nullptr;
bool available=false;

// Keep the original NVS layout. Only the two factory entries with the lab
// factors and no subsequent field calibration use the compression correction.
const forcecurve::Curve* curve(const Profile& p) {
  if (p.date[0]) return nullptr;
  if (p.kg==100 && p.factor==forcecurve::smallFactor) return &forcecurve::small;
  if (p.kg==1000 && p.factor==forcecurve::largeFactor) return &forcecurve::large;
  return nullptr;
}
bool plausible(const Profile& p,double raw) {
  return !p.factor || fabs(raw-p.baseline)<=200000;
}
void begin() {
  Preferences db;
  if (!db.begin("utm-cells",false)) return;
  if (!db.isKey("profiles")) {
    catalog.slots[0]={100,980.665,0,-1182419,1,"100 kg"};
    catalog.slots[1]={1000,9806.65,0,16800,2,"1000 kg"};
    available=true;
  } else if (db.getBytesLength("profiles")==sizeof catalog) {
    Catalog saved;
    if (db.getBytes("profiles",&saved,sizeof saved)==sizeof saved && saved.version==1) {
      catalog=saved;
      available=true;
    }
  }
  db.end();
  // Upgrade untouched starter entries, preserving saved factors and deletions.
  for (auto& p:catalog.slots) {
    if (!p.id || p.factor || p.date[0]) continue;
    if (p.kg==100 && p.baseline==-1182419) p.factor=forcecurve::smallFactor;
    if (p.kg==1000 && p.baseline==16800) p.factor=forcecurve::largeFactor;
  }
}
bool save(const Catalog& next) {
  Preferences db;
  if (!available || !db.begin("utm-cells",false)) return false;
  bool ok=db.putBytes("profiles",&next,sizeof next)==sizeof next;
  db.end();
  if (ok) catalog=next;
  return ok;
}
Profile* find(const String& id) {
  for (auto& p:catalog.slots) if (p.id && String(p.id)==id) return &p;
  return nullptr;
}
bool matches() { return selected && selected==find(server.arg("cell")); }
String json() {
  String out="[";
  for (const auto& p:catalog.slots) {
    if (!p.id) continue;
    if (out.length()>1) out+=",";
    out+="{\"id\":"+String(p.id)+",\"name\":"+jsonText(p.name)+",\"kg\":"+String(p.kg,6)
        +",\"limit\":"+String(p.limit,6)+",\"factor\":"+String(p.factor,9)
        +",\"lab\":"+String(curve(p)?"true":"false")
        +",\"baseline\":"+String(p.baseline,2)+",\"date\":"+jsonText(p.date)+"}";
  }
  return out+"]";
}
bool number(const char* key,double& v) {
  String s=server.arg(key); char* end;
  v=strtod(s.c_str(),&end);
  return !s.isEmpty() && !*end && isfinite(v) && v>=0.000001 && v<=1e6;
}
}
