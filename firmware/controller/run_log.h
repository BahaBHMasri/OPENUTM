#pragma once

// Rows are immutable once published. Only the web server task resets a run
// or reads pages. The HX711 task is the single producer.
namespace runlog {
struct Row {
  uint32_t elapsed;
  int32_t adc;
  uint32_t droRaw;
  float force, travel, droMM;
  int32_t left, right;
};
constexpr size_t capacity = 3000;
Row rows[capacity];
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
size_t count = 0;
uint32_t missed = 0, start = 0, duration = 0;
bool active = false, usePulses=false;
uint32_t motorId=0;

void reset() {
  portENTER_CRITICAL(&lock);
  active = false;
  count = 0;
  missed = 0;
  portEXIT_CRITICAL(&lock);
}
void begin(uint32_t timestamp, uint32_t limit,uint32_t id,bool pulseSource) {
  portENTER_CRITICAL(&lock);
  motorId=id; usePulses=pulseSource;
  start = timestamp;
  duration = limit;
  active = true;
  portEXIT_CRITICAL(&lock);
}
void end() {
  portENTER_CRITICAL(&lock);
  active = false;
  portEXIT_CRITICAL(&lock);
}
void append(uint32_t timestamp, int32_t adc, bool valid, float force, const dro::Reading& position) {
  auto motion=motor::read();
  Row row{0,adc,position.raw,force,0,position.fresh?position.mm():NAN,INT32_MIN,INT32_MIN};
  portENTER_CRITICAL(&lock);
  row.elapsed = timestamp - start;
  if (active && row.elapsed <= duration) {
    bool motorValid=motion.fresh() && motion.frame.id==motorId;
    if (motorValid) { row.left=motion.frame.a; row.right=motion.frame.b; }
    row.travel=usePulses?motion.mm():row.droMM;
    if (valid && (usePulses?motorValid:position.fresh) && count < capacity) rows[count++] = row;
    else ++missed;
  }
  portEXIT_CRITICAL(&lock);
}
size_t size(uint32_t& skipped) {
  portENTER_CRITICAL(&lock);
  size_t result = count;
  skipped = missed;
  portEXIT_CRITICAL(&lock);
  return result;
}
void page() {
  if (server.arg("id") != currentTest) { server.send(409,"text/plain","Run changed"); return; }
  uint32_t offset;
  if (!parseMillis(server.arg("offset"),0,capacity,offset)) { server.send(400,"text/plain","Invalid offset"); return; }
  uint32_t skipped;
  const size_t limit = std::min(size(skipped),size_t(offset+100));
  String body = "[";
  for (size_t i=offset;i<limit;++i) {
    const Row& row=rows[i];
    if (i!=offset) body+=',';
    body+="["+String(row.elapsed)+","+String(row.force,6)+","+String(row.travel,5)+","+String(row.adc)+","+(isfinite(row.droMM)?String(row.droRaw):String("null"))+","+
      (isfinite(row.droMM)?String(row.droMM,2):String("null"))+","+
      (row.left==INT32_MIN?String("null,null"):String(row.left)+","+String(row.right))+"]";
  }
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",body+"]");
}
}
