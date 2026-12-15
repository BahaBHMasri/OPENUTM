#pragma once
const char LOAD_CELL_PAGE[] PROGMEM=R"PAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Manage load cells</title><link rel="stylesheet" href="/styles.css">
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
.calibration #profile{width:100%}
.calibration #profile-info,.calibration #message{overflow-wrap:anywhere}
.calibration #delete{color:#e97765}
.calibration #editor{margin-top:16px}
</style></head><body><div id="lab-v2" class="calibration"><main>
<a href="/">← Test station</a><h1>Manage load cells</h1>
<section class="panel"><h3>Installed load cell</h3>
<label>Profile<select id="profile" disabled></select></label>
<p class="note" id="profile-info"></p>
<div class="cal-row"><button id="add">Add profile</button><button id="edit">Edit</button><button id="delete">Delete</button></div>
<form id="editor" hidden>
<div class="cal-row"><label>Name<input id="name" required maxlength="48"></label>
<label>Rated capacity (kg)<input type="number" id="kg" min="0.001" step="any" required></label>
<label>Force limit (N)<input type="number" id="limit" min="0.001" max="20000" step="any" required></label></div>
<p class="note">Choose a limit below the weakest component’s rating. Allow for fixture weight and stopping travel. Changing capacity clears calibration.</p>
<div class="cal-row"><button class="primary" type="submit" id="save">Save profile</button><button type="button" id="cancel">Cancel</button></div>
</form><p id="message" role="status"></p></section>
<section class="panel monitor"><h3>Live force</h3><output id="force">—</output></section>
<section class="panel"><h3>Tare and calibrate</h3>
<p class="note">Remove the load and tare. Then apply a known mass.</p>
<div class="cal-row"><button id="tare" disabled>Tare unloaded</button></div>
<div class="cal-row"><label>Reference mass (kg)<input id="reference" type="number" step="any" min="0" placeholder="e.g. 1.5"></label>
<label>Calibration date<input type="date" id="date"></label>
<button id="calibrate" disabled>Calibrate</button></div><p class="note">Calibration saves the measured counts per newton and unloaded baseline to the selected profile. Verify with independent loads before use.</p></section>
<button id="download" disabled>Download rolling CSV</button>
</main></div><script>
const el=id=>document.getElementById(id);
let sample=null,pending=false,tracking=false,error='';
let editing=null,version='',generation=0;
const current=()=>sample?.profiles?.find(p=>p.id===sample.profile);
const date=new Date();
el('date').value=new Date(date-date.getTimezoneOffset()*60000).toISOString().slice(0,10);
function render(){
 const busy=pending||!sample||sample.busy||sample.test_busy;
 const cell=current(), list=sample?.profiles||[], key=JSON.stringify(list);
 if(version!==key){
   el('profile').replaceChildren(new Option('Select a load cell',''));
   for(const p of list)el('profile').add(new Option(p.name,p.id));
   version=key;
 }
 el('profile').value=cell?.id||'';
 el('profile-info').textContent=cell?[cell.kg+' kg rated',cell.limit+' N limit',cell.factor?cell.factor.toFixed(4)+' counts/N · '+(cell.lab?'Compression lab fit':cell.date):'Uncalibrated'].join(' · '):sample?.preview?'Preview from '+list.find(p=>p.id===sample.preview)?.name+'. Select the installed cell to manage it.':'Select the cell physically installed on the machine.';
 el('editor').hidden=editing===null;
 el('profile').disabled=busy||editing!==null;
 el('add').disabled=busy||editing!==null||list.length>=8;
 el('edit').disabled=el('delete').disabled=busy||editing!==null||!cell;
 el('save').disabled=busy;
 const valid=sample?.available&&!sample.saturated;
 el('force').textContent=!sample?'—':sample.saturated?'Overrange':!sample.profile&&!sample.preview?'Select cell':!sample.calibrated?'Uncalibrated':
   Number.isFinite(sample.force_n)?sample.force_n.toFixed(3)+' N':'—';
 el('tare').disabled=busy||!valid||!cell||editing!==null;
 el('calibrate').disabled=busy||!valid||!cell||editing!==null||!sample?.tared;
 el('download').disabled=busy;
 el('reference').disabled=busy;
 el('message').textContent=error||(!sample?'Controller unavailable':sample.test_busy?'Test in progress':
   !valid?(sample.saturated?'ADC saturated':'Waiting for load cell'):
   sample.busy?'Collecting samples…':tracking?sample.message:'');
}
async function poll(){
 const seq=generation;
 try{const r=await fetch('/api/loadcell',{cache:'no-store',signal:AbortSignal.timeout(4000)});
 if(!r.ok)throw Error(); const next=await r.json();if(seq===generation)sample=next;}
 catch{if(seq===generation)sample=null;}finally{render();setTimeout(poll,350);}
}
async function adjust(path,data){
 if(pending)return;
 generation++;pending=true;tracking=false;error='';render();
 try{const r=await fetch(path,{method:'POST',body:new URLSearchParams(data),signal:AbortSignal.timeout(5000)});
 if(!r.ok)throw Error(await r.text());generation++;tracking=true;if(sample)sample.busy=true;
 if(data.action){editing=null;tracking=false;}}
 catch(e){error=e.message;}finally{pending=false;render();}
}
const change=(action,cell,values={})=>adjust('/api/loadcell/profile',{action,cell,...values});
el('profile').onchange=e=>{if(e.target.value)change('select',e.target.value);else render();};
function edit(p){
 editing=p?.id||0;
 el('name').value=p?.name||'';
 el('kg').value=p?.kg||'';
 el('limit').value=p?.limit||'';
 render();el('name').focus();
}
el('add').onclick=()=>edit(null);
el('edit').onclick=()=>edit(current());
el('cancel').onclick=()=>{editing=null;render();};
el('delete').onclick=()=>{
 const p=current();
 if(p&&confirm('Delete '+p.name+' and its saved calibration?'))change('delete',p.id);
};
el('editor').onsubmit=e=>{
 e.preventDefault();
 change(editing?'edit':'add',editing,{name:el('name').value,kg:el('kg').value,limit:el('limit').value});
};
el('tare').onclick=()=>adjust('/api/loadcell/tare',{cell:current().id});
el('calibrate').onclick=()=>{
 const kg=el('reference').valueAsNumber;
 if(!Number.isFinite(kg)||kg<=0){error='Enter a nonzero mass in kg.';render();return;}
 if(!el('date').value){error='Choose a calibration date.';render();return;}
 if(current().factor&&!confirm('Replace the saved calibration with a single reference mass for '+current().name+'?'))return;
 adjust('/api/loadcell/calibrate',{mass_kg:kg,date:el('date').value,cell:current().id});
};
el('download').onclick=()=>{location.href='/api/loadcell.csv';};
poll();
</script></body></html>)PAGE";
