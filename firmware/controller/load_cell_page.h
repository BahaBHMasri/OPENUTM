#pragma once
const char LOAD_CELL_PAGE[] PROGMEM=R"PAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Load cell calibration</title><link rel="stylesheet" href="/styles.css">
<style>
#lab-v2.calibration main{max-width:680px;margin:auto;padding:28px 16px}
.calibration h1{font-size:26px;margin:16px 0}
.calibration a{color:var(--ink)}
.calibration .panel{margin-bottom:14px}
.calibration output{display:block;font-size:clamp(28px,6vw,44px);font-variant-numeric:tabular-nums;margin-top:8px}
.calibration .monitor{border-left:3px solid var(--line)}
#lab-v2.calibration .cal-row{display:flex;align-items:end;gap:12px;flex-wrap:wrap;margin-top:12px}
#lab-v2.calibration label{margin:0}
#lab-v2.calibration input{max-width:180px}
.calibration #message:empty{display:none}
</style></head><body><div id="lab-v2" class="calibration"><main>
<a href="/">← Test station</a><h1>Load cell calibration</h1>
<section class="panel monitor"><h3>Live force</h3><output id="force">—</output></section>
<section class="panel"><h3>Tare and calibrate</h3>
<p class="note">Remove the load and tare. Then apply a known mass.</p>
<div class="cal-row"><button id="tare" disabled>Tare unloaded</button></div>
<div class="cal-row"><label>Reference mass (kg)<input id="reference" type="number" step="any" placeholder="e.g. -5 kg"></label>
<button id="calibrate" disabled>Calibrate</button></div><p id="message" role="status"></p></section>
<button id="download" disabled>Download rolling CSV</button>
</main></div><script>
const el=id=>document.getElementById(id);
let sample=null,pending=false,tracking=false,error='';
function render(){
 const busy=pending||!sample||sample.busy||sample.test_busy;
 const valid=sample?.available&&!sample.saturated;
 el('force').textContent=!sample?'—':!sample.calibrated?'Uncalibrated':sample.saturated?'Overrange':
   Number.isFinite(sample.force_n)?sample.force_n.toFixed(3)+' N':'—';
 el('tare').disabled=busy||!valid;
 el('calibrate').disabled=busy||!valid||!sample?.tared;
 el('download').disabled=busy;
 el('reference').disabled=busy;
 el('message').textContent=error||(!sample?'Controller unavailable':sample.test_busy?'Test in progress':
   !valid?(sample.saturated?'ADC saturated':'Waiting for load cell'):
   sample.busy?'Collecting samples…':tracking?sample.message:'');
}
async function poll(){
 try{const r=await fetch('/api/loadcell',{cache:'no-store',signal:AbortSignal.timeout(4000)});
 if(!r.ok)throw Error(); sample=await r.json();}
 catch{sample=null;}finally{render();setTimeout(poll,350);}
}
async function adjust(path,data){
 if(pending)return;
 pending=true;tracking=false;error='';render();
 try{const r=await fetch(path,{method:'POST',body:new URLSearchParams(data),signal:AbortSignal.timeout(5000)});
 if(!r.ok)throw Error(await r.text());tracking=true;if(sample)sample.busy=true;}
 catch(e){error=e.message;}finally{pending=false;render();}
}
el('tare').onclick=()=>adjust('/api/loadcell/tare',{});
el('calibrate').onclick=()=>{
 const kg=el('reference').valueAsNumber;
 if(!Number.isFinite(kg)||kg===0){error='Enter a nonzero mass in kg.';render();return;}
 adjust('/api/loadcell/calibrate',{mass_kg:kg});
};
el('download').onclick=()=>{location.href='/api/loadcell.csv';};
poll();
</script></body></html>)PAGE";
