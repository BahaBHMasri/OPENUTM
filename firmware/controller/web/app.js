// Material Test Console — controller status, test setup and camera files.
(()=>{
const root=document.getElementById('lab-v2'),el=id=>root.querySelector('#'+id);
let runId=null, runRows=[],runError='';
let hardware=null,online=false,polling=false,commandPending=false;

const work=root.querySelector('.work');
const rail=document.createElement('aside');rail.className='right-rail';
work.prepend(root.querySelector('.test-toolbar'));
root.querySelector('.run-controls').prepend(el('phase'));
work.append(rail);
const devices=document.createElement('section');
devices.className='panel devices';
devices.innerHTML='<h3>Hardware</h3>'+['Motors','DRO','Load cell'].map((name,i)=>
 '<div class="device-row"><span>'+name+'</span><span class="device-state"><i class="camera-light" id="device-light-'+i+'"></i><span id="device-text-'+i+'">—</span></span></div>').join('');
devices.insertAdjacentHTML('beforeend',
 '<div id="camera-state" aria-live="polite"></div>'+
 '<div><div class="summary-row"><span>Test images</span><strong id="camera-frames"></strong></div>'+
 '<div class="summary-row"><span>Latest capture</span><strong id="camera-last"></strong></div></div>');
const fileTools=document.createElement('div');fileTools.className='file-tools';
fileTools.append(root.querySelector('.downloads'),root.querySelector('.developer-options'));
rail.append(devices,fileTools);
const measurements=document.createElement('div');measurements.className='measurements';
work.insertBefore(measurements,rail);
const lower=document.createElement('section');lower.className='lower';
measurements.append(el('graphs'),lower);
const nav=root.querySelector('nav');el('tab-graphs').remove();el('tab-data').textContent='Measurement records';el('tab-results').textContent='Detailed results';lower.append(nav,el('data'),el('results'));
const current=document.createElement('div');current.innerHTML='<span>Live force</span><strong id="current-force">—</strong>';root.querySelector('.metrics').prepend(current);
const duration=document.createElement('div');duration.innerHTML='<span>Elapsed time</span><strong id="duration">00:00</strong>';root.querySelector('.metrics').append(duration);


const standards={tensile:['ISO 527-2:2025','Tensile · moulding/extrusion plastics'],bend:['ISO 178:2019','Flexural · plastics'],compression:['ISO 604:2002','Compression · plastics']};
const typeNames={tensile:'Tensile',bend:'3-point bend',compression:'Compression'};
const PRESETS_KEY='material-test-console-presets-v1';
let presets=readPresets(),editingPreset='',setupView='setup';
function validPreset(p){return p&&typeof p.id==='string'&&/^preset-[a-z0-9-]+$/.test(p.id)&&typeof p.name==='string'&&p.name.trim().length>0&&p.name.length<=80&&Object.hasOwn(typeNames,p.type)&&Number.isFinite(p.speed)&&p.speed>=.001&&p.speed<=1000&&typeof p.notes==='string'&&p.notes.length<=300&&(p.displacement==null||(Number.isFinite(p.displacement)&&p.displacement>=.001&&p.displacement<=1000))&&(p.strainPercent==null||(Number.isFinite(p.strainPercent)&&p.strainPercent>=.001&&p.strainPercent<=1000&&p.type!=='bend'&&(p.type!=='compression'||p.strainPercent<100)))&&!(p.displacement!=null&&p.strainPercent!=null);}
function readPresets(){try{const saved=JSON.parse(localStorage.getItem(PRESETS_KEY));return Array.isArray(saved)?saved.filter(validPreset).slice(0,100):[];}catch{return [];}}
function writePresets(){try{localStorage.setItem(PRESETS_KEY,JSON.stringify(presets));return true;}catch{return false;}}
function builtin(type){return {id:'iso',name:standards[type][0],type,speed:1,notes:'Example procedure only. Confirm the speed for your edition, specimen and measurement method.'};}
function selectedPreset(){return state.standard==='none'?null:state.standard==='iso'?builtin(state.type):presets.find(p=>p.id===state.standard&&p.type===state.type)||null;}
function effectiveSpeed(){return state.standard==='none'?state.speed:state.standardSpeed??selectedPreset()?.speed??1;}
function selectPreset(id){state.standard=id;const p=selectedPreset();state.standardName=p?.name||'';state.standardSpeed=p?.speed??null;state.standardDisplacement=p?.displacement??null;state.standardStrain=p?.strainPercent??null;state.targetSource=hasPresetTarget()?'preset':'manual';}
function option(select,value,label){const o=document.createElement('option');o.value=value;o.textContent=label;select.append(o);}
function drawPresetChoices(){
 const s=el('standard');s.replaceChildren();option(s,'none','None — custom test');
 const b=builtin(state.type);option(s,'iso',b.name+' · example');
 for(const p of presets.filter(p=>p.type===state.type))option(s,p.id,p.name);
 if(state.standard!=='none'&&state.standard!=='iso'&&!presets.some(p=>p.id===state.standard&&p.type===state.type))option(s,state.standard,(state.standardName||'Saved procedure')+' · saved settings');
 s.value=state.standard;
}
function renderPresetLibrary(){
 const s=el('preset-editor');s.replaceChildren();option(s,'','Add a new standard');
 for(const t of Object.keys(typeNames))option(s,'builtin-'+t,builtin(t).name+' · example');
 for(const p of presets)option(s,p.id,p.name+' · '+typeNames[p.type]);
 s.value=editingPreset;
 el('delete-preset').disabled=!presets.some(p=>p.id===editingPreset)||['running','preparing'].includes(state.phase)||loading;
}
function fillPresetEditor(){
 const p=editingPreset.startsWith('builtin-')?builtin(editingPreset.slice(8)):presets.find(p=>p.id===editingPreset);
 el('preset-name').value=p?.name||'';el('preset-type').value=p?.type||state.type;el('preset-speed').value=p?.speed??1;el('preset-notes').value=p?.notes||'';el('preset-displacement').value=p?.displacement??'';el('preset-strain').value=p?.strainPercent??'';el('preset-target-kind').value=p?.strainPercent!=null?'strain':'displacement';renderTargetEditor();
 el('preset-feedback').textContent=editingPreset.startsWith('builtin-')?'Saving creates your own copy of this example procedure.':'';
 renderPresetLibrary();
}
function setSetupView(view){setupView=view;el('setup-pane').hidden=view!=='setup';el('standards-pane').hidden=view!=='standards';el('specimen-pane').hidden=view!=='specimen';el('setup-tab').setAttribute('aria-pressed',String(view==='setup'));el('standards-tab').setAttribute('aria-pressed',String(view==='standards'));el('specimen-tab').setAttribute('aria-pressed',String(view==='specimen'));}
function hasPresetTarget(){return state.standardDisplacement!=null||state.standardStrain!=null;}
function renderTargetEditor(){const strain=el('preset-target-kind').value==='strain';el('preset-strain-label').hidden=!strain;el('preset-displacement-label').hidden=strain;}
function effectiveTarget(){if(state.targetSource!=='preset')return state.targetDisplacement;return state.standardStrain!=null?state.length*state.standardStrain/100:state.standardDisplacement??state.targetDisplacement;}
function testDuration(){return effectiveTarget()/effectiveSpeed()*60;}
function totalSamples(){return Math.ceil(testDuration()*(state.sampleRate||50)-1e-9)+1;}
function previewLimit(){return totalSamples()>200000;}
function targetOutOfRange(){return !Number.isFinite(effectiveTarget())||effectiveTarget()<=0||effectiveTarget()>1000;}


const defaults={version:4,positionSource:'dro',targetDisplacement:3,targetSource:'manual',standardDisplacement:null,standardStrain:null,type:'tensile',standard:'none',standardName:'',standardSpeed:null,speed:1,capture:2,camerasEnabled:false,sampleRate:50,shape:'rectangle',diameter:10,width:10,thickness:4,length:50,specimen:'',phase:'ready',tab:'data',raw:false,selected:0,count:0};
function validate(s){
 const t={...defaults};if(!s||![2,3,4].includes(s.version))return t;
 for(const k of ['type','phase','tab']){const allowed=k==='type'?Object.keys(standards):k==='phase'?['example','ready','complete','stopped']:['graphs','data','results'];if(allowed.includes(s[k]))t[k]=s[k];}
 for(const k of ['speed','capture','width','thickness','length','diameter'])if(Number.isFinite(s[k])&&s[k]>0&&s[k]<=1000)t[k]=s[k];
 t.shape=s.shape==='cylinder'?'cylinder':'rectangle';if(t.capture<.01||t.capture>30)t.capture=defaults.capture;
 if(Number.isInteger(s.sampleRate)&&s.sampleRate>=1&&s.sampleRate<=1000)t.sampleRate=s.sampleRate;
 t.positionSource=s.positionSource==='pulses'?'pulses':'dro';

 t.standard=typeof s.standard==='string'&&(s.standard==='iso'||presets.some(p=>p.id===s.standard&&p.type===t.type))?s.standard:'none';
 const preset=t.standard==='iso'?builtin(t.type):presets.find(p=>p.id===t.standard);
 t.standardName=preset?.name||'';t.standardSpeed=preset?.speed??null;
 t.targetDisplacement=Number.isFinite(s.targetDisplacement)&&s.targetDisplacement>=.001&&s.targetDisplacement<=1000?s.targetDisplacement:3;
 t.standardDisplacement=preset?.displacement??null;t.standardStrain=preset?.strainPercent??null;t.targetSource=s.targetSource==='preset'&&(t.standardDisplacement!=null||t.standardStrain!=null)?'preset':'manual';
 t.raw=s.raw===true;
 // Old saved previews used a different time model; begin with a clean setup.
 t.phase='ready';t.count=0;t.selected=0;return t;
}
let state=validate(readSavedState()),timer=null,startedAt=0,coords={},imported=null,loading=false;
save(); // Drop specimen names left by older console versions.
if(state.tab==='graphs')state.tab='data';
function readSavedState(){try{return JSON.parse(localStorage.getItem('material-test-console-v2'));}catch{return null;}}
function save(){if(imported)return;try{localStorage.setItem('material-test-console-v2',JSON.stringify({...state,specimen:undefined,camerasEnabled:undefined,phase:['running','preparing'].includes(state.phase)?'stopped':state.phase}));}catch{}}
// CSV format: optional console metadata, then a unit-labelled header and records.
function parseCsv(text) {
  text = text.replace(/^\uFEFF/, '');
  const first = text.split(/\r?\n/).find(line => line.trim() && !line.trim().startsWith('#')) || '';
  const delimiter = first.includes('\t') ? '\t' : first.includes(';') ? ';' : ',';
  const rows = []; let row = [], cell = '', quoted = false, closed = false;
  const pushCell = () => { row.push(cell); cell = ''; closed = false; };
  const pushRow = () => { pushCell(); if (row.some(value => value.trim())) rows.push(row); row = []; };
  for (let i = 0; i < text.length; i++) {
    const ch = text[i];
    if (quoted) {
      if (ch === '"' && text[i + 1] === '"') { cell += '"'; i++; }
      else if (ch === '"') { quoted = false; closed = true; }
      else cell += ch;
    } else if (ch === '"') {
      if (cell.trim() || closed) throw Error('Unexpected quote in CSV.');
      cell = ''; quoted = true;
    } else if (ch === delimiter) pushCell();
    else if (ch === '\n' || ch === '\r') { if (ch === '\r' && text[i + 1] === '\n') i++; pushRow(); }
    else { if (closed && ch.trim()) throw Error('Unexpected text after a quoted CSV value.'); if (!closed) cell += ch; }
  }
  if (quoted) throw Error('CSV contains an unclosed quoted value.');
  if (cell || row.length || closed) pushRow();
  return rows;
}
function csvSettings(settings) {
  const keys = ['loadCell','forceModel','forceLimitN','cellCapacityKg','cellCalibrationDate','countsPerN','type','shape','width','thickness','diameter','length','speed','capture','standard','specimen','standardName','standardSpeed','sampleRate','camerasEnabled','targetDisplacement','targetSource','positionSource','standardDisplacement','standardStrain'];
  return Object.fromEntries(keys.map(key => [key, settings[key]]));
}
function validateCsvSettings(settings) {
  if (!settings || typeof settings !== 'object' || Array.isArray(settings)) throw Error('Invalid specimen settings.');
  if (!['tensile', 'bend', 'compression'].includes(settings.type) || !['rectangle', 'cylinder'].includes(settings.shape)) throw Error('Unsupported test type or specimen shape in CSV.');
  for (const k of ['width','thickness','diameter','length','speed','capture']) {
    if (!Number.isFinite(settings[k]) || settings[k] <= 0 || settings[k] > 1000) throw Error('Invalid '+k+' in CSV settings.');
  }
  if (settings.capture < .01 || settings.capture > 30 || !(typeof settings.standard==='string'&&settings.standard.length<=100)) throw Error('Invalid capture interval or standard in CSV settings.');
  if (typeof settings.specimen !== 'string' || settings.specimen.length > 30) throw Error('Invalid specimen ID in CSV settings.');
  for(const key of ['targetDisplacement','standardDisplacement'])if(settings[key]!=null&&(!Number.isFinite(settings[key])||settings[key]<.001||settings[key]>1000))throw Error('Invalid displacement target in CSV.');
  if(settings.standardStrain!=null&&(!Number.isFinite(settings.standardStrain)||settings.standardStrain<.001||settings.standardStrain>1000||settings.type==='bend'||(settings.type==='compression'&&settings.standardStrain>=100)))throw Error('Invalid strain target in CSV.');
  if(settings.standardStrain!=null&&settings.standardDisplacement!=null)throw Error('CSV preset has conflicting endpoint definitions.');
  if(settings.targetSource!==undefined&&!['manual','preset'].includes(settings.targetSource))throw Error('Invalid displacement target source.');
  if(settings.targetSource==='preset'&&settings.standardDisplacement==null&&settings.standardStrain==null)throw Error('Preset displacement is missing.');
  if(settings.sampleRate!==undefined&&settings.sampleRate!==null&&(!Number.isInteger(settings.sampleRate)||settings.sampleRate<1||settings.sampleRate>1000))throw Error('Invalid sampling rate in CSV settings.');
  if(settings.camerasEnabled!==undefined&&typeof settings.camerasEnabled!=='boolean')throw Error('Invalid camera setting in CSV.');
  if(settings.standardSpeed!==undefined&&settings.standardSpeed!==null&&(!Number.isFinite(settings.standardSpeed)||settings.standardSpeed<=0||settings.standardSpeed>1000))throw Error('Invalid preset speed in CSV.');
  if(settings.standardName!==undefined&&(typeof settings.standardName!=='string'||settings.standardName.length>80))throw Error('Invalid preset name in CSV.');
  if(settings.standard!=='none'&&settings.standard!=='iso'&&(!settings.standardName||!settings.standardSpeed))throw Error('Custom standards need a name and speed in CSV metadata.');
}
function decodeTestCsv(text, current) {
  if (text.length > 50 * 1024 * 1024) throw Error('Choose a CSV smaller than 50 MB.');
  let settings = null, kind = 'imported', records = [];
  for (const row of parseCsv(text)) {
    if (row[0].trim() === '# settings') {
      if (settings) throw Error('CSV contains duplicate settings.');
      try { settings = JSON.parse(row[1]); } catch { throw Error('The CSV test settings are invalid.'); }
    } else if (row[0].trim() === '# data_kind') {
      kind = row[1]?.trim() === 'simulated' ? 'simulated' : 'imported';
    } else if (!row[0].trim().startsWith('#')) records.push(row);
  }
  const hasSettings = settings !== null;
  if (hasSettings) {
    validateCsvSettings(settings);
  } else settings = {...current,loadCell:undefined,forceModel:undefined,cellCapacityKg:undefined,forceLimitN:undefined,countsPerN:undefined,cellCalibrationDate:undefined};
  const config = csvSettings(settings);
  if (records.length < 2) throw Error('CSV needs a header and at least one measurement row.');
  if (records.length > 200001) throw Error('This local viewer supports up to 200,000 measurement rows per file.');
  const normalize = s => s.trim().toLowerCase().replace(/[^a-z0-9]/g, '');
  const header = records.shift().map(normalize);
  const aliases = {time:['times','timesec','timeseconds'], f:['forcen','loadn'], d:['displacementmm','travelmm','drodisplacementmm'], frame:['frame','frameid'], adc:['adccounts','rawadccounts'], dro:['drocounts','rawdrocounts'],droMM:['dromm'],left:['leftpulses'],right:['rightpulses']};
  const columns = {};
  for (const [key,names] of Object.entries(aliases)) {
    const found = header.map((name,i) => names.includes(name) ? i : -1).filter(i => i >= 0);
    if (found.length > 1) throw Error('Ambiguous duplicate '+key+' columns.');
    columns[key] = found.length ? found[0] : -1;
  }
  if (['time','f','d'].some(key => columns[key] < 0)) throw Error('Required columns: time_s, force_n, displacement_mm (seconds, newtons, millimetres).');
  const number = (row,key,index,optional=false) => {
    const cell = columns[key] < 0 ? '' : row[columns[key]].trim();
    if (!cell && optional) return null;
    if (!cell || !/^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(cell) || !Number.isFinite(Number(cell))) throw Error('Invalid '+key+' at measurement row '+(index+1)+'.');
    return Number(cell);
  };
  let previous = -Infinity;
  const rows = records.map((row,i) => {
    if (row.length !== header.length) throw Error('Wrong number of columns at measurement row '+(i+1)+'.');
    const p = {i,time:number(row,'time',i),f:number(row,'f',i),d:number(row,'d',i),frame:number(row,'frame',i,true),adc:number(row,'adc',i,true),dro:number(row,'dro',i,true),droMM:number(row,'droMM',i,true),left:number(row,'left',i,true),right:number(row,'right',i,true)};
    if (p.time < 0 || p.time < previous) throw Error('Timestamps must be nonnegative and ordered (row '+(i+1)+').');
    if (p.frame !== null && (!Number.isSafeInteger(p.frame) || p.frame < 0)) throw Error('Frame IDs must be nonnegative integers.');
    previous = p.time; return p;
  });
  config.positionSource=settings.positionSource==='pulses'?'pulses':'dro';
  config.sampleRate=hasSettings?(settings.sampleRate??null):null;
  config.camerasEnabled=hasSettings?(settings.camerasEnabled??true):rows.some(p=>p.frame!==null);
  config.standardName=hasSettings?(settings.standardName??(settings.standard==='iso'?standards[settings.type][0]:'')):(current.standardName||'');
  config.standardSpeed=hasSettings?(settings.standardSpeed??(settings.standard==='iso'?1:null)):current.standardSpeed;
  config.targetDisplacement=hasSettings?(settings.targetDisplacement??3):current.targetDisplacement;
  config.standardStrain=hasSettings?(settings.standardStrain??null):(current.standardStrain??null);
  config.standardDisplacement=hasSettings?(settings.standardDisplacement??null):current.standardDisplacement;
  config.targetSource=hasSettings?(settings.targetSource??'manual'):current.targetSource;
  const details={};
  for (const key of ['Test ID','Run status','Skipped samples','Selected cameras','Procedure notes','Setup source']) {
    if (hasSettings && settings[key]!=null) details[key]=settings[key];
  }
  return {rows, settings:config, hasSettings, kind, details};
}
function encodeTestCsv(rows, settings, kind, details = {}) {
  const cell = value => '"'+String(value ?? '').replaceAll('"','""')+'"';
  const config = csvSettings(settings);
  Object.assign(config, details);
  const lines = [ ['# material-test-console','1'], ['# data_kind',kind], ['# settings',JSON.stringify(config)], ['# strain_source',settings.positionSource==='pulses'?'Motor pulse travel estimate':'DRO travel estimate'], ['time_s','force_n','displacement_mm','frame_id','adc_counts','dro_counts','stress_mpa','strain_percent','dro_mm','left_pulses','right_pulses'] ];
  for (const p of rows) lines.push([p.time,p.f,p.d,p.frame,p.adc,p.dro,p.stress,p.strain,p.droMM,p.left,p.right]);
  return '\uFEFF'+lines.map(row => row.map(cell).join(',')).join('\r\n')+'\r\n';
}

function area(s=state){return s.shape==='cylinder'?Math.PI*s.diameter**2/4:s.width*s.thickness;}

function readings(s=state){
  const base=imported?imported.rows:runRows;
  const bending=s.type==='bend';
  const depth=s.shape==='cylinder'?s.diameter:s.thickness;
  const stressFactor=bending
    ? (s.shape==='cylinder'?8*s.length/(Math.PI*s.diameter**3):3*s.length/(2*s.width*s.thickness**2))
    : 1/area(s);
  const strainFactor=bending?600*depth/s.length**2:100/s.length;
  return base.map(p=>({...p,stress:p.f*stressFactor,strain:p.d*strainFactor}));
}
function syncInputs(){el('position-source').value=state.positionSource;el('type').value=state.type;drawPresetChoices();for(const k of ['capture','width','thickness','length','diameter','shape','specimen'])el(k).value=state[k];el('speed').value=effectiveSpeed();el('sample-rate').value=state.sampleRate??'';el('sample-rate').placeholder=imported?'Not recorded':'';el('cameras-enabled').checked=state.camerasEnabled;el('target-source').value=state.targetSource;el('target-displacement').value=effectiveTarget();}
function pointContent(p){return 'Frame '+(p.frame===null?'not recorded':String(p.frame).padStart(3,'0'))+' · '+p.time.toFixed(4)+' s · '+p.f.toFixed(1)+' N · '+p.d.toFixed(2)+' mm · '+p.stress.toFixed(2)+' MPa · '+p.strain.toFixed(3)+'%';}
// Shared by screen and print charts: rounded ticks and headroom around the data.
function chartAxis(values,intervals=5){
 let min=0,max=0;for(const v of values){if(Number.isFinite(v)){min=Math.min(min,v);max=Math.max(max,v);}}
 if(min===max)max=1;
 const span=max-min,pad=span*.04;
 if(min<0)min-=pad;if(max>0)max+=pad;
 const raw=(max-min)/intervals,power=10**Math.floor(Math.log10(raw));
 const step=([1,2,2.5,5,10].find(n=>n*power>=raw)||10)*power;
 const low=Math.floor(min/step),high=Math.ceil(max/step);
 const ticks=Array.from({length:high-low+1},(_,i)=>Number(((low+i)*step).toPrecision(12)));
 return {min:ticks[0],max:ticks.at(-1),step,ticks};
}
function axisLabel(value,step){
 if(value===0)return '0';
 if(Math.abs(value)>=1e7||Math.abs(step)<1e-5)return Number(value.toPrecision(4)).toString();
 const decimals=Math.min(8,Math.max(0,-Math.floor(Math.log10(step)))+(String(step/10**Math.floor(Math.log10(step))).startsWith('2.5')?1:0));
 return value.toFixed(decimals).replace(/(\.\d*?[1-9])0+$|\.0+$/, '$1');
}
// Shape-preserving interpolation: passes through samples without overshooting extrema.
// Repeated/reversing x values retain their acquisition order; vertical segments stay straight.
function smoothChartPath(points){
 if(!points.length)return '';
 const slopes=points.slice(1).map((p,i)=>p.x===points[i].x?null:(p.y-points[i].y)/(p.x-points[i].x));
 const tangent=points.map((p,i)=>{
  if(i===0)return slopes[0]??0;
  if(i===points.length-1)return slopes[i-1]??0;
  const a=slopes[i-1],b=slopes[i];
  if(a===null||b===null||a*b<=0||(p.x-points[i-1].x)*(points[i+1].x-p.x)<=0)return 0;
  return 2*a*b/(a+b);
 });
 const n=v=>Number(v.toFixed(2));
 let path=`M${n(points[0].x)},${n(points[0].y)}`;
 for(let i=1;i<points.length;i++){
  const a=points[i-1],b=points[i],dx=b.x-a.x;
  if(!dx){path+=`L${n(b.x)},${n(b.y)}`;continue;}
  path+=`C${n(a.x+dx/3)},${n(a.y+tangent[i-1]*dx/3)} ${n(b.x-dx/3)},${n(b.y-tangent[i]*dx/3)} ${n(b.x)},${n(b.y)}`;
 }
 return path;
}
function chartDisplayPoints(points,buckets=600){
 if(points.length<=buckets)return points;
 const selected=new Set([0,points.length-1]),step=Math.ceil(points.length/buckets);
 for(let i=0;i<points.length;i+=step){let lo=i,hi=i;const end=Math.min(i+step,points.length);
  for(let j=i+1;j<end;j++){if(points[j].y<points[lo].y)lo=j;if(points[j].y>points[hi].y)hi=j;}
  selected.add(i);selected.add(lo);selected.add(hi);selected.add(end-1);
 }
 return [...selected].sort((a,b)=>a-b).map(i=>points[i]);
}
function drawChart(id,stress){const svg=el(id);if(svg.getBoundingClientRect().width<20)return;const data=readings(),w=svg.getBoundingClientRect().width,h=236,l=65,r=w-16,t=10,b=h-28;const values=data.map(p=>stress?p.strain:p.d), ys=data.map(p=>stress?p.stress:p.f);const xa=chartAxis(values,Math.max(3,Math.min(6,Math.floor((w-80)/85)))),ya=chartAxis(ys);const x=v=>l+(v-xa.min)/(xa.max-xa.min)*(r-l),y=v=>b-(v-ya.min)/(ya.max-ya.min)*(b-t);let s='';for(const v of ya.ticks){s+=`<line x1="${l}" x2="${r}" y1="${y(v)}" y2="${y(v)}" stroke="var(--line)"/><text x="${l-7}" y="${y(v)+4}" text-anchor="end">${axisLabel(v,ya.step)}</text>`;}for(const [i,v] of xa.ticks.entries()){s+=`<text x="${x(v)}" y="${h-7}" text-anchor="${i===xa.ticks.length-1?'end':i===0?'start':'middle'}">${axisLabel(v,xa.step)}</text>`;}coords[id]=data.map(p=>({x:x(stress?p.strain:p.d),y:y(stress?p.stress:p.f),i:p.i}));if(data.length){s+=`<path fill="none" stroke="var(--teal)" stroke-width="2.4" stroke-linejoin="round" d="${smoothChartPath(chartDisplayPoints(coords[id]))}"/>`;const p=coords[id][Math.min(state.selected,data.length-1)];if(p)s+=`<line x1="${p.x}" x2="${p.x}" y1="${t}" y2="${b}" stroke="var(--sub)" stroke-dasharray="3 4"/><circle cx="${p.x}" cy="${p.y}" r="5" fill="var(--teal)" stroke="var(--paper)" stroke-width="2"/>`;}else s+=`<text x="${w/2}" y="80" text-anchor="middle">No measurements recorded</text>`;svg.innerHTML=s;}
function inspect(){const data=readings(),p=data[Math.min(state.selected,data.length-1)];el('point-label').textContent=p?'Sample '+String(p.i).padStart(3,'0'):'No measurements';el('point-data').textContent=p?pointContent(p):'Select a recorded sample to inspect its measurements.';el('sample').max=Math.max(0,state.count-1);el('sample').value=state.selected;el('sample').disabled=!state.count;drawChart('force-chart',false);drawChart('stress-chart',true);table();}
function table(){const data=readings(),a=Math.max(0,Math.min(state.selected-3,data.length-7)),subset=data.slice(a,a+7);const head=state.raw?['Time (s)','ADC counts','DRO counts','Frame']:['Time (s)','Force (N)','Travel (mm)','Stress (MPa)','Strain (%)','Frame'];el('data-head').innerHTML='<tr>'+head.map(x=>'<th>'+x+'</th>').join('')+'</tr>';el('data-body').innerHTML=subset.map(p=>'<tr class="'+(p.i===state.selected?'selected':'')+'">'+(state.raw?[p.time.toFixed(4),p.adc??'—',p.dro??'—',p.frame??'—']:[p.time.toFixed(4),p.f.toFixed(1),p.d.toFixed(2),p.stress.toFixed(2),p.strain.toFixed(3),p.frame??'—']).map(x=>'<td>'+x+'</td>').join('')+'</tr>').join('')||'<tr><td colspan="5">No measurements yet</td></tr>';el('raw').setAttribute('aria-pressed',String(state.raw));el('calibrated').setAttribute('aria-pressed',String(!state.raw));}
// Reports are self-contained snapshots rendered entirely by the browser.
function reportEscape(value){return String(value??'—').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}
function reportChart(rows,xkey,ykey,xlabel,ylabel){
 const w=700,h=230,l=65,r=680,t=20,b=185;
 const xa=chartAxis(rows.map(p=>p[xkey]),6),ya=chartAxis(rows.map(p=>p[ykey]));
 const x=v=>l+(v-xa.min)/(xa.max-xa.min)*(r-l),y=v=>b-(v-ya.min)/(ya.max-ya.min)*(b-t);
 let svg=`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" role="img" aria-label="${reportEscape(ylabel+' versus '+xlabel)}"><title>${reportEscape(ylabel+' versus '+xlabel)}</title>`;
 for(const v of ya.ticks)svg+=`<path d="M${l} ${y(v)}H${r}" stroke="#4d524b"/><text x="${l-8}" y="${y(v)+4}" text-anchor="end">${axisLabel(v,ya.step)}</text>`;
 for(const [i,v] of xa.ticks.entries())svg+=`<text x="${x(v)}" y="${b+17}" text-anchor="${i===0?'start':i===xa.ticks.length-1?'end':'middle'}">${axisLabel(v,xa.step)}</text>`;
 const points=chartDisplayPoints(rows.map(p=>({x:x(p[xkey]),y:y(p[ykey])})));
 svg+=rows.length?`<path d="${smoothChartPath(points)}" fill="none" stroke="#837f78" stroke-width="1.7" stroke-linejoin="round"/>`:'<text x="350" y="100" text-anchor="middle">No measurements recorded</text>';
 return svg+`<text x="${l}" y="12">${reportEscape(ylabel)}</text><text x="350" y="225" text-anchor="middle">${reportEscape(xlabel)}</text></svg>`;
}
function buildReport(model){
 const {settings:s,rows,created,source,status,testId,metrics}=model,e=reportEscape;
 const fmt=(n,d=2)=>Number.isFinite(n)?n.toFixed(d):'Not recorded';
 const pairs=items=>'<dl>'+items.map(([k,v])=>'<div><dt>'+e(k)+'</dt><dd>'+e(v)+'</dd></div>').join('')+'</dl>';
 const geometry=s.shape==='cylinder'?[['Cross-section','Circular'],['Diameter',fmt(s.diameter)+' mm']]:[['Cross-section','Rectangular'],['Width',fmt(s.width)+' mm'],[s.type==='bend'?'Bending depth':'Thickness',fmt(s.thickness)+' mm']];
 geometry.push([s.type==='bend'?'Support span':s.type==='compression'?'Initial height':'Gauge length',fmt(s.length)+' mm']);
 return `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>${e(s.specimen)} - ${e(typeNames[s.type])} test report</title><style>
 @page{size:A4;margin:14mm}*{box-sizing:border-box}body{font:12px/1.45 Arial,sans-serif;color:#837f78;background:#081919;margin:0}main{max-width:800px;margin:24px auto;background:#081919;padding:32px}h1{font-size:25px;margin:4px 0 8px}h2{font-size:15px;margin:18px 0 8px;color:#837f78}header{border-bottom:3px solid #837f78;padding-bottom:14px}p{margin:6px 0}.muted,dt{color:#837f78}dl{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px 20px;margin:10px 0}dl div{break-inside:avoid}dd{margin:2px 0 0;font-weight:bold;overflow-wrap:anywhere}.metrics{border:1px solid #4d524b;padding:8px 14px;border-radius:5px}.plot{break-inside:avoid}svg{width:100%;display:block}svg text{font:11px Arial;fill:#837f78}.actions{max-width:800px;margin:20px auto;padding:0 12px;display:flex;align-items:center;gap:16px}button{background:#65060e;color:#837f78;border:0;border-radius:5px;padding:12px 18px;cursor:pointer}footer{border-top:1px solid #4d524b;margin-top:18px;padding-top:8px;color:#837f78;font-size:10px}@media print{body{background:#081919}main{max-width:none;margin:0;padding:0}.actions{display:none}h2{break-after:avoid}}@media screen and (max-width:600px){main{padding:18px;margin:10px}dl{grid-template-columns:repeat(2,minmax(0,1fr))}}
 </style></head><body><div class="actions"><button id="print-report">Print / save PDF</button></div><main><header><p class="muted">MATERIAL TEST REPORT · ${e(typeNames[s.type])}</p><h1>Specimen ${e(s.specimen)}</h1><p>${e(status)}</p><p class="muted">Report generated: ${e(created)} · ${e(testId?'Test ID: '+testId:'Imported record')}</p></header>
 <h2>Test setup</h2>${pairs([['Data source',source],['Load cell',s.loadCell||'Not recorded'],...(s.loadCell?[['Capacity',s.cellCapacityKg+' kg'],['Force limit',s.forceLimitN+' N'],['Calibration',s.forceModel||s.cellCalibrationDate||'Not recorded'],['Counts per newton',s.countsPerN]]:[]),['Displacement source',s.positionSource==='pulses'?'Motor pulses':'DRO'],['Procedure',s.standard==='none'?'Custom test':s.standardName||s.standard],['Configured speed',fmt(model.speed)+' mm/min'],['Travel target',fmt(model.target)+' mm'],['Requested sampling rate',s.sampleRate?s.sampleRate+' Hz':'Not recorded'],['Recorded duration',fmt(model.duration)+' s'],...geometry])}
 <h2>${e(typeNames[s.type])} results</h2><div class="metrics">${pairs(metrics)}</div>
 ${rows.length?`<section class="plot"><h2>${s.type==='bend'?'Load–deflection':'Force–displacement'}</h2>${reportChart(rows,'d','f','Machine travel (mm)','Force (N)')}</section><section class="plot"><h2>${s.type==='bend'?'Flexural':'Engineering'} stress–strain</h2>${reportChart(rows,'strain','stress','Estimated strain (%)','Stress (MPa)')}</section>`:''}
 <footer>Generated by Material Test Console. This report is a self-contained snapshot. Measurement records are available separately through CSV export.</footer></main></body></html>`;
}
function reportAvailable(){return (imported||runRows.length===hardware?.recorded)&&!loading&&!commandPending&&!hardware?.running&&!hardware?.preparing&&!!(imported?.rows.length||(['complete','stopped'].includes(state.phase)&&hardware?.test_id));}
function openReport(){
 if(!reportAvailable())return;
 results();
 const rows=readings();
 const metrics=Array.from(el('result-rows').querySelectorAll('.result-metric'),n=>[n.querySelector('span').textContent,n.querySelector('strong').textContent]);
 let saved;
 try{saved=downloadSettings().settings;}catch(e){el('feedback').textContent=e.message;return;}
 const model={settings:{...state,loadCell:saved.loadCell,forceModel:saved.forceModel,cellCapacityKg:saved.cellCapacityKg,forceLimitN:saved.forceLimitN,cellCalibrationDate:saved.cellCalibrationDate,countsPerN:saved.countsPerN,camerasEnabled:imported?state.camerasEnabled:hardware?.capture_enabled,positionSource:imported?state.positionSource:hardware?.position_source},rows,created:new Date().toLocaleString(),source:imported?(imported.kind==='simulated'?'IMPORTED SIMULATION — '+imported.name:'Imported measurements — '+imported.name):'Controller measurements',status:imported?(imported.kind==='simulated'?'Simulation report':'Imported test · completion not recorded'):state.phase==='stopped'?'Stopped test · partial run':'Completed controller run',testId:imported?null:hardware.test_id,metrics,speed:effectiveSpeed(),target:effectiveTarget(),duration:rows.length?rows.at(-1).time-rows[0].time:(hardware?.elapsed_ms||0)/1000};
 const html=buildReport(model),preview=window.open('','_blank');
 if(!preview){el('feedback').textContent='Allow pop-ups for this site, then select Export PDF report again.';return;}
 preview.document.open();preview.document.write(html);preview.document.close();preview.opener=null;
 preview.document.getElementById('print-report').onclick=()=>{preview.focus();preview.print();};
 el('feedback').textContent='';
}

function results(){
 const data=readings(),type=state.type;
 const peak=data.reduce((a,b)=>!a||Math.abs(b.f)>Math.abs(a.f)?b:a,null);
 const maxTravel=data.reduce((m,p)=>Math.max(m,Math.abs(p.d)),0);
 const maxStrain=data.reduce((m,p)=>Math.max(m,Math.abs(p.strain)),0);
 const format=(v,n,unit)=>data.length&&Number.isFinite(v)?Math.abs(v).toFixed(n)+' '+unit:'—';
 const names={compression:['Compression results','Peak compressive load','Peak compressive stress','Maximum compression · travel estimate','Travel at peak load'],tensile:['Tensile results','Peak tensile load','Peak tensile stress','Maximum tensile strain · travel estimate','Travel at peak load'],bend:['3-point bend results','Peak bending load','Peak flexural stress · estimate','Maximum flexural strain · estimate','Travel at peak load']};
 const n=names[type];
 el('results-title').textContent=n[0];
 const rows=[[n[1],format(peak?.f,1,'N')],[n[2],format(peak?.stress,2,'MPa')],[n[3],format(maxStrain,3,'%')],[n[4],format(peak?.d,2,'mm')],[type==='bend'?'Maximum deflection · travel estimate':'Maximum recorded travel',format(maxTravel,2,'mm')],[type==='bend'?'Support span':'Original cross-section',type==='bend'?state.length.toFixed(2)+' mm':area().toFixed(2)+' mm²']];
 el('result-rows').innerHTML=rows.map(([label,value])=>'<div class="result-metric"><span>'+label+'</span><strong>'+value+'</strong></div>').join('');
 el('result-state').textContent=!data.length?'No measurements':['running','preparing'].includes(state.phase)?'Provisional':state.phase==='stopped'?'Partial test':'Recorded peaks';
}
function render(){
 const running=state.phase==='running',busy=running||state.phase==='preparing'||loading||commandPending,data=readings(),last=data.at(-1);
 el('rectangle-fields').hidden=state.shape==='cylinder';el('cylinder-fields').hidden=state.shape!=='cylinder';
 el('area-note').textContent='Cross-sectional area: '+area().toFixed(2)+' mm²';
 el('session-title').textContent=state.specimen?'Specimen '+state.specimen:'Specimen';
 el('phase').textContent=({imported:'Imported test',example:'Example results',ready:'Ready to test',running:'Test running',complete:'Test complete',stopped:'Stopped · partial data'})[state.phase];
 root.querySelectorAll('.setup-sidebar input,.setup-sidebar select,.setup-sidebar textarea').forEach(e=>e.disabled=busy);
 el('speed').disabled=busy||state.standard!=='none'||!!imported;
 el('position-source').disabled=busy||!!imported;
 el('target-source').disabled=busy||!!imported;
 el('preset-target-option').disabled=state.standard==='none'||!hasPresetTarget();
 el('target-displacement').disabled=busy||!!imported||state.targetSource==='preset';
 el('target-note').textContent=effectiveTarget()+' mm at '+effectiveSpeed()+' mm/min → '+testDuration().toFixed(2)+' seconds. '+(state.targetSource==='preset'?(state.standardStrain!=null?state.standardStrain+'% × '+state.length+' mm '+(state.type==='compression'?'initial height':'reference length')+' = '+effectiveTarget()+' mm. Travel-based strain estimate.':'Target supplied by your saved procedure.'):'Manual target, independent of the speed preset.')+(targetOutOfRange()?' Calculated displacement is outside the supported 0–1000 mm range.':'');
 el('capture').disabled=busy||!state.camerasEnabled||!!imported;
 el('sample-rate').disabled=busy||!!imported;el('cameras-enabled').disabled=busy||!!imported;
 el('save-preset').disabled=busy;el('delete-preset').disabled=busy||!presets.some(p=>p.id===editingPreset);
 el('method-note').textContent=state.standard==='none'?'Custom mode · choose travel speed manually.':(state.standardName||selectedPreset()?.name||'Saved procedure')+' · speed fixed at '+effectiveSpeed()+' mm/min. '+(state.standard==='iso'?'Example procedure; verify against your chosen method.':'Your saved procedure settings.');
 el('sampling-note').textContent=state.sampleRate?((1000/state.sampleRate).toFixed(2)+' ms between readings. Requested acquisition rate; hardware limits still apply.'):'Sampling rate was not recorded in this CSV.';
 el('run-summary').textContent=effectiveTarget()+' mm target · '+effectiveSpeed()+' mm/min · '+(state.sampleRate??'—')+' Hz · cameras '+(state.camerasEnabled?'enabled':'off');
 el('length-label').textContent=state.type==='bend'?'Support span (mm)':state.type==='compression'?'Initial height (mm)':'Reference length (mm)';
 el('thickness-label').textContent=state.type==='bend'?'Depth in bending direction (mm)':'Thickness (mm)';
 el('geometry-note').textContent=state.type==='bend'?'Support span is the distance between supports. Deflection uses recorded machine travel.':state.type==='compression'?'Enter the initial specimen height before loading.':'Enter the initial gauge length before loading.';
 el('stress-title').textContent=state.type==='bend'?'Flexural stress–strain':'Engineering stress–strain';el('stress-axis').textContent=state.type==='bend'?'Flexural stress (MPa)':'Engineering stress (MPa)';el('strain-axis').textContent=state.type==='bend'?'Estimated flexural strain (%)':'Estimated engineering strain (%)';
 const elapsed=last?last.time-data[0].time:0;el('duration').textContent=elapsed.toFixed(2)+' s';
 el('peak').innerHTML=(data.length?data.reduce((m,p)=>Math.max(m,Math.abs(p.f)),0).toFixed(0):'—')+' <small>N</small>';
 const canDownload=['example','complete','stopped','imported'].includes(state.phase);
 el('start').disabled=busy||targetOutOfRange();el('stop').disabled=!running;el('images').disabled=!canDownload||!state.camerasEnabled||!!imported;el('csv').disabled=!canDownload||loading;
 el('download-note').textContent=running?'Downloads available when the test ends.':'Files for the current test.';
 for(const tab of ['graphs','data','results']){el(tab).hidden=tab==='graphs'?false:state.tab!==tab;if(el('tab-'+tab))el('tab-'+tab).setAttribute('aria-pressed',String(state.tab===tab));}
 inspect();results();
 el('import-csv').disabled=busy;el('csv-file').disabled=busy;el('start').textContent='Start test';el('import-note').hidden=!imported;

 if(imported){
  el('import-note').textContent=imported.name+' · '+data.length.toLocaleString()+' records · '+(imported.kind==='simulated'?'Saved simulation. ':'Imported measurements. ')+(imported.hasSettings?'Settings restored from CSV. ':'No specimen settings in file: check the current test type and geometry. ')+'Stress and strain are recalculated from force, travel and current geometry; supplied stress/strain columns are not used.';
  el('result-state').textContent=imported.kind==='simulated'?'Imported simulation':'Imported test';
 }
 renderHardware();
 el('report').disabled=!reportAvailable();
}

function invalidate(){if(imported)return;clearInterval(timer);state.phase='ready';state.count=0;state.selected=0;el('feedback').textContent='';}
for(const k of ['type','standard','shape'])el(k).onchange=()=>{
 if(['running','preparing'].includes(state.phase)||loading)return;
 if(k==='standard')selectPreset(el(k).value);else state[k]=el(k).value;
 if(k==='type'){selectPreset('none');state.length=state.type==='bend'?64:state.type==='compression'?20:50;}
 invalidate();syncInputs();render();save();
};
for(const k of ['speed','capture','width','thickness','length','diameter'])el(k).onchange=()=>{
 if(['running','preparing'].includes(state.phase)||loading)return;
 const v=Number(el(k).value);if(!Number.isFinite(v)||v<=0||v>1000||(k==='capture'&&(v<.01||v>30))){el('validation').textContent=k==='capture'?'Capture interval must be between 0.01 and 30 seconds.':'Enter a value greater than 0 and no more than 1000.';syncInputs();return;}
 el('validation').textContent='';state[k]=v;invalidate();syncInputs();render();save();
};
el('position-source').onchange=()=>{
 if(commandPending||loading||imported||['preparing','running'].includes(state.phase))return;
 state.positionSource=el('position-source').value;render();save();
};
el('target-source').onchange=()=>{if(['running','preparing'].includes(state.phase)||imported||loading)return;state.targetSource=el('target-source').value==='preset'&&hasPresetTarget()?'preset':'manual';invalidate();syncInputs();render();save();};
el('target-displacement').onchange=()=>{if(['running','preparing'].includes(state.phase)||imported||loading||state.targetSource==='preset')return;const v=Number(el('target-displacement').value);if(!Number.isFinite(v)||v<.001||v>1000){el('validation').textContent='Displacement must be between 0.001 and 1000 mm.';syncInputs();return;}state.targetDisplacement=v;el('validation').textContent='';invalidate();syncInputs();render();save();};
el('sample-rate').onchange=()=>{if(['running','preparing'].includes(state.phase)||imported||loading)return;const v=Number(el('sample-rate').value);if(!Number.isInteger(v)||v<1||v>1000){el('validation').textContent='Sampling rate must be a whole number between 1 and 1000 Hz.';syncInputs();return;}state.sampleRate=v;el('validation').textContent='';invalidate();syncInputs();render();save();};
el('camera-mask').onchange=renderHardware;
el('cameras-enabled').onchange=()=>{if(['running','preparing'].includes(state.phase)||imported||loading||el('cameras-enabled').disabled)return;state.camerasEnabled=el('cameras-enabled').checked;invalidate();syncInputs();render();save();};
el('specimen').onchange=()=>{if(['running','preparing'].includes(state.phase)||loading)return;state.specimen=el('specimen').value.trim();invalidate();render();save();};
function installedCell(){
 return hardware?.profiles?.find(p=>p.id===hardware.loadcell?.profile);
}
function mismatch(p){
 return !!p?.factor && Number.isFinite(hardware?.loadcell?.raw_counts) &&
   Math.abs(hardware.loadcell.raw_counts-p.baseline)>200000;
}
let profileOptions='',cellError='';
const mismatchWarning='Wrong load cell or preload. Check the cell and unload the fixture.';
el('cell-profile').onchange=async e=>{
 const id=e.target.value;
 if(!id||commandPending){render();return;}
 commandPending=true;runError='';cellError='';render();
 try{
  await command('/api/loadcell/profile',{action:'select',cell:id});
  await pollController();
 }catch(e){cellError=e.message.startsWith('Wrong load cell')?mismatchWarning:e.message;}
 finally{commandPending=false;render();}
};
el('start').onclick=async()=>{
 if(commandPending||!online||['running','preparing'].includes(state.phase)||loading)return;
 const duration=Math.round(testDuration()*1000),interval=Math.round(state.capture*1000);
 if(targetOutOfRange()||!Number.isFinite(duration)||duration<1||duration>86400000){runError='Choose a target and speed giving a test duration of 1 ms to 24 hours.';render();return;}
 const profile=installedCell();
 if(cellError||!profile?.factor||mismatch(profile))return;
 runError='';commandPending=true;render();
 try{
  const steps=Math.round(effectiveTarget()*6400),rate=Math.round(effectiveSpeed()*6400*1000/60);
  const settings=csvSettings(state);
  Object.assign(settings,{loadCell:profile.name,cellCapacityKg:profile.kg,forceLimitN:profile.limit,countsPerN:profile.factor,cellCalibrationDate:profile.date||null,forceModel:profile.lab?"Compression lab fit v1":undefined});
  settings.speed=effectiveSpeed();
  settings.capture=interval/1000;
  const notes=selectedPreset()?.notes;
  if(notes) settings['Procedure notes']=notes;
  await command('/api/run',{cell:profile.id,camera_mask:el('camera-mask').value,settings:JSON.stringify(settings),steps,rate_mhz:rate,source:state.positionSource,type:state.type,duration_ms:duration,interval_ms:interval,enabled:state.camerasEnabled?1:0});
  imported=null;state.count=0;state.selected=0;state.phase='preparing';runError='';
  await pollController();
 }catch(error){
  if(error.message.startsWith('Unexpected unloaded reading'))cellError=mismatchWarning;
  else if(error.message.startsWith('Select a calibrated profile'))cellError=error.message;
  else runError=error.message;
 }
 finally{commandPending=false;render()}
};
el('stop').onclick=async()=>{
 if(commandPending)return;commandPending=true;
 try{await command('/api/stop');runError='';await pollController()}
 catch(error){runError=error.message}
 finally{commandPending=false;render()}
};
el('specimen-tab').onclick=()=>setSetupView('specimen');el('setup-tab').onclick=()=>setSetupView('setup');el('standards-tab').onclick=()=>setSetupView('standards');
el('preset-target-kind').onchange=renderTargetEditor;
el('preset-editor').onchange=()=>{editingPreset=el('preset-editor').value;fillPresetEditor();};
el('save-preset').onclick=()=>{
 if(['running','preparing'].includes(state.phase)||loading)return;
 const name=el('preset-name').value.trim(),type=el('preset-type').value,speed=Number(el('preset-speed').value),notes=el('preset-notes').value.trim();
 const existing=presets.find(p=>p.id===editingPreset),id=existing?.id||'preset-'+Date.now().toString(36)+'-'+Math.random().toString(36).slice(2,8);
 const isStrain=el('preset-target-kind').value==='strain';const rawTarget=el('preset-displacement').value.trim();const displacement=isStrain||rawTarget===''?null:Number(rawTarget);const strainPercent=isStrain?Number(el('preset-strain').value):null;const next={id,name,type,speed,notes,displacement,strainPercent};
 if(!validPreset(next)){el('preset-feedback').textContent='Enter a name, test type, speed from 0.001 to 1000 mm/min, and a valid endpoint. Strain targets require tensile or compression; compression strain must be greater than 0 and below 100%.';return;}
 if(presets.some(p=>p.id!==id&&p.type===type&&p.name.toLowerCase()===name.toLowerCase())){el('preset-feedback').textContent='A preset with this name already exists for this test type. Select it to edit.';return;}
 if(!existing&&presets.length>=100){el('preset-feedback').textContent='The library holds up to 100 presets. Delete an unused one first.';return;}
 presets=existing?presets.map(p=>p.id===id?next:p):[...presets,next];editingPreset=id;
 const persisted=writePresets();
 if(state.standard===id&&!imported){if(type!==state.type)selectPreset('none');else selectPreset(id);invalidate();}
 renderPresetLibrary();syncInputs();render();save();el('preset-feedback').textContent='Saved for '+typeNames[type]+'. '+(persisted?'Stored in this browser.':'Browser storage is unavailable; saved for this session only.');
};
el('delete-preset').onclick=()=>{
 if(['running','preparing'].includes(state.phase)||loading||!presets.some(p=>p.id===editingPreset))return;
 const id=editingPreset;presets=presets.filter(p=>p.id!==id);editingPreset='';const persisted=writePresets();
 if(state.standard===id&&!imported){selectPreset('none');invalidate();}
 fillPresetEditor();syncInputs();render();save();el('preset-feedback').textContent=persisted?'Preset removed.':'Removed for this session; browser storage is unavailable.';
};
root.querySelectorAll('[data-tab]').forEach(b=>b.onclick=()=>{state.tab=b.dataset.tab;render();save();});
for(const k of ['raw','calibrated'])el(k).onclick=()=>{state.raw=k==='raw';table();save();};
el('sample').oninput=()=>{state.selected=Number(el('sample').value);inspect();};el('sample').onchange=save;
for(const id of ['force-chart','stress-chart']){const select=e=>{const a=coords[id]||[];if(!a.length)return;const rect=el(id).getBoundingClientRect(),x=e.clientX-rect.left,y=e.clientY-rect.top;const distance=p=>(p.x-x)**2+(p.y-y)**2;state.selected=a.reduce((best,p)=>distance(p)<distance(best)?p:best,a[0]).i;inspect();};el(id).onpointermove=select;el(id).onclick=e=>{select(e);save();};}
el('report').onclick=openReport;
function downloadSettings() {
  if (imported) return {settings:state, details:imported.details};
  if (!hardware || runId!==hardware.test_id || runRows.length!==hardware.recorded) {
    throw Error('Wait for all measurements to load.');
  }
  // Use the setup attached to these rows even after a refresh or a form edit.
  const settings=hardware.run_settings ? JSON.parse(hardware.run_settings) : csvSettings(state);
  validateCsvSettings(settings);
  settings.positionSource=hardware.position_source ?? settings.positionSource;
  if (!hardware.run_settings) settings.camerasEnabled=hardware.capture_enabled ?? settings.camerasEnabled;
  const details={
    'Test ID':runId,
    'Run status':hardware.phase,
    'Skipped samples':hardware.skipped,
    'Selected cameras':({1:'Camera 1',2:'Camera 2',3:'Both'})[hardware.camera_mask],
    'Procedure notes':settings['Procedure notes']
  };
  if (!hardware.run_settings) details['Setup source']='Current form (original setup unavailable)';
  return {settings,details};
}
el('csv').onclick=()=>{
  if (commandPending || loading || hardware?.running || hardware?.preparing) return;
  let setup;
  try { setup=downloadSettings(); }
  catch(error) { el('feedback').textContent='Cannot export CSV. '+error.message; return; }
  const {settings,details}=setup;
  const rows=readings(settings);
  if (!rows.length) return;
  const csv=encodeTestCsv(rows,settings,imported?.kind ?? 'measured',details);
  const blob=new Blob([csv],{type:'text/csv;charset=utf-8'});
  const url=URL.createObjectURL(blob),a=document.createElement('a');
  a.href=url;a.download=(settings.specimen.replace(/[^a-z0-9_-]/gi,'_')||'test')+'-test.csv';
  document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),10000);
  el('feedback').textContent='CSV exported with measurements and test settings.';
};
el('import-csv').onclick=()=>{if(state.phase!=='running'&&!loading)el('csv-file').click();};
el('csv-file').onchange=async()=>{
  const file=el('csv-file').files?.[0];if(!file||['running','preparing'].includes(state.phase)||loading)return;
  loading=true;render();el('feedback').textContent='Reading CSV…';
  try{
    if(file.size>50*1024*1024)throw Error('Choose a CSV smaller than 50 MB.');
    const parsed=decodeTestCsv(await file.text(),state);
    // Commit only after the complete file passes validation.
    clearInterval(timer);imported={...parsed,name:file.name};
    state={...state,...parsed.settings,phase:'imported',count:parsed.rows.length,selected:0,tab:'data',raw:false};
    syncInputs();el('validation').textContent='';el('feedback').textContent='CSV loaded successfully.';
  }catch(error){el('feedback').textContent='Could not import: '+error.message+' Your current test is unchanged.';}
  finally{loading=false;el('csv-file').value='';render();}
};
el('images').onclick=async()=>{
 if(!online||hardware?.running||hardware?.preparing)return;
 try{
  const response=await fetch('/download-ready',{signal:AbortSignal.timeout(15000)});
  if(!response.ok)throw Error(await response.text());
  location.href='/download';el('feedback').textContent='Image download requested.';
 }catch(error){el('feedback').textContent=error.message}
};
async function command(path,values={}){
 const response=await fetch(path,{method:'POST',body:new URLSearchParams(values),signal:AbortSignal.timeout(10000)});
 const message=await response.text();if(!response.ok)throw Error(message);return message;
}
function renderHardware(){
 const running=hardware?.running===true,preparing=hardware?.preparing===true,busy=running||preparing;
 const cameras=hardware?.cameras||[];
 const cameraAvailable=online && cameras.some(c=>c.online);
 const selection=el('camera-mask');
 if(hardware?.camera_count===1) selection.value='1';
 if(busy && hardware?.camera_mask) selection.value=String(hardware.camera_mask);
 const mask=Number(selection.value);
 const missing=state.camerasEnabled && [1,2].some(id=>(mask & (1<<(id-1))) && !cameras.find(c=>c.id===id)?.online);
 selection.disabled=!state.camerasEnabled||busy||commandPending||loading||!!imported||hardware?.camera_count===1;
 const capture=el('cameras-enabled');
 capture.checked=state.camerasEnabled;
 capture.disabled=(!cameraAvailable&&!capture.checked)||busy||commandPending||loading||!!imported;
 el('capture').disabled=capture.disabled||!capture.checked;
 const current=cameras.filter(c=>c.participant&&c.test===hardware?.test_id&&c.online&&c.sd);
 const imageCount=current.reduce((sum,c)=>sum+c.files,0);
 
 const profile=installedCell(), cell=hardware?.loadcell, menu=el('cell-profile');
 const key=JSON.stringify(hardware?.profiles||[]);
 if(key!==profileOptions){
  menu.replaceChildren();option(menu,'','Select installed cell');
  for(const p of hardware?.profiles||[])option(menu,p.id,p.name+(p.factor?'':' · uncalibrated'));
  profileOptions=key;
 }
 // A rejected selection leaves the previous profile active on the controller.
 // Require an explicit re-selection before this browser can start a run.
 menu.value=cellError?'':(profile?.id||'');
 menu.disabled=!online||busy||commandPending||loading||!!cell?.busy;
 const warn=!busy&&mismatch(profile);
 const notice=cellError||(warn?mismatchWarning:
   profile&&!profile.factor?'Calibrate in Developer Options → Manage load cells.':
   profile&&!busy&&(!cell.available||cell.saturated)?'Check the load cell signal.':'');
 el('cell-note').textContent=notice;
 el('start').textContent=preparing&&cell?.busy?'Zeroing…':preparing?'Preparing…':'Start test';
 el('start').disabled=!!cellError||warn||!profile?.factor||!cell?.available||cell.saturated||cell.busy||missing||!online||hardware?.motor?.online===false||busy||commandPending||loading||targetOutOfRange();
 el('stop').disabled=!busy||commandPending;
 el('csv').disabled=!(imported || (hardware?.recorded && state.count===hardware.recorded))||busy||loading;
 el('images').disabled=!online||busy||commandPending||hardware?.capture_busy||!imageCount;
 el('source-label').textContent=!imported&&hardware?.skipped?hardware.skipped+' skipped samples':'';
 el('sampling-note').textContent=state.sampleRate?(1000/state.sampleRate).toFixed(2)+' ms sampling interval.':'Sampling rate not recorded.';
 el('target-note').textContent=effectiveTarget()+' mm at '+effectiveSpeed()+' mm/min · estimated duration '+testDuration().toFixed(2)+' s.';
 el('capture-note').textContent=missing?'Selected camera offline. Check the connection or change the selection.':
   capture.checked?'Selected cards are cleared. Each camera must save a reference image before motion.':'';
 const errors={sd_init_failed:'SD card unavailable',sd_clear_failed:'Unable to clear SD card',test_marker_failed:'Unable to prepare storage',image_directory_failed:'Storage unavailable',trigger_timeout:'No capture trigger received',capture_failed:'Capture failed',sd_write_failed:'Unable to save image'};
 el('camera-state').innerHTML=[1,2].map(id=>{
  const c=cameras.find(c=>c.id===id),available=online&&c?.online;
  const label=preparing && hardware.camera_mask && !(hardware.camera_mask & (1<<(id-1)))?'Not selected':!available?'Status unavailable':c.preparation==='clearing'?'Clearing SD card':!c.sd?'SD card unavailable':c.error?(errors[c.error]||'Camera needs attention'):c.ready?'Ready':'Preparing';
  const light=available?'online':'offline';
  return '<div class="device-row camera-status-row"><div><span>Camera '+id+'</span><span class="note">'+label+'</span></div>'+
    '<span class="device-state"><i class="camera-light" data-status="'+light+'" aria-hidden="true"></i>'+
    (available?'Online':'Offline')+'</span></div>';
 }).join('');
 const unavailable=hardware?.phase==='ready' && hardware?.motor?.online===false;
 el('phase').dataset.status=!online?'offline':imported?'imported':unavailable?'unavailable':hardware?.phase||'ready';
 el('camera-frames').textContent=preparing?hardware.message:imageCount+' images in this test';
 const last=current.filter(c=>c.saved).at(-1);
 el('camera-last').textContent=last?'Image '+parseInt(last.saved.split('-')[1],16):'—';
 el('camera-last').title=last?last.saved:'';
 el('run-error').textContent=runError||(hardware?.phase==='error'||(running&&hardware.camera_mask&&!hardware.capture_enabled)?hardware.message:'');
 el('download-note').textContent=imageCount?'Download images before the next capture run.':'';
 if(!imported){
  el('phase').textContent=!online?'Controller offline':unavailable?'Not ready':({ready:'Ready',preparing:cell?.busy?'Zeroing load cell':'Preparing test',running:'Test running',complete:'Test complete',stopped:'Test stopped',error:'Test error'})[hardware?.phase]||'Ready';
  el('duration').textContent=((hardware?.elapsed_ms||0)/1000).toFixed(2)+' s';
 }
}
async function pollController(){
 if(polling)return;polling=true;
 let connected=false;
 try{
  const response=await fetch('/api/status',{cache:'no-store',signal:AbortSignal.timeout(4000)});
  if(!response.ok)throw Error('Controller status unavailable');
  const next=await response.json();
  if(next.online!==true||typeof next.running!=='boolean')throw Error('Invalid controller response');
  if(hardware && next.boot!==hardware.boot){
    if(!imported){state.specimen='';el('specimen').value='';}
    state.camerasEnabled=false;runError='';cellError='';runId=null;runRows=[];
  }
  hardware=next;online=true;connected=true;
  if(next.running||next.preparing){state.camerasEnabled=next.capture_enabled===true;state.positionSource=next.position_source;el('position-source').value=state.positionSource;imported=null;state.phase=next.preparing?'preparing':'running';state.count=0}
  else if(!imported)state.phase=next.phase;
  if(runId!==next.test_id){runRows=[];runId=next.test_id;if(!imported)state.selected=0}
  if(!imported){
   while(runRows.length<next.recorded){
    const page=await fetch('/api/measurements?id='+encodeURIComponent(runId)+'&offset='+runRows.length,{cache:'no-store',signal:AbortSignal.timeout(4000)});
    if(!page.ok)throw Error('Could not load measurements');
    const rows=await page.json();
    if(!rows.length)break;
    for(const [ms,f,d,adc,dro,droMM,left,right] of rows)runRows.push({i:runRows.length,time:ms/1000,f,d,adc,dro,droMM,left,right,frame:null});
   }
   if(!imported)state.count=runRows.length;
  }
 }catch(error){online=false}
 finally{
  el('controller-lamp').dataset.status=connected?'online':'offline';
  el('controller-connection').textContent=connected?'Connected':'Disconnected';
  polling=false;render();
 }
}
function renderLive(sample){
 const cell=sample?.loadcell, dro=sample?.dro;
 const motor=sample?.motor;
 const status=[!!motor?.online,Number.isFinite(dro?.mm),!!cell?.available];
 status.forEach((present,i)=>{
   el('device-light-'+i).dataset.status=sample?(present?'online':'offline'):'unknown';
   el('device-text-'+i).textContent=sample?(present?'Online':'Offline'):'—';
 });
 el('current-force').textContent=cell?.saturated?'Overrange':cell && !cell.profile&&!cell.preview?'Select cell':cell && !cell.calibrated?'Uncalibrated':
   cell?.busy?'Adjusting…':Number.isFinite(cell?.force_n)?cell.force_n.toFixed(2)+' N':'—';
 const pulseMode=state.positionSource==='pulses',travel=pulseMode?motor?.mm:dro?.mm;
 el('position-label').textContent=pulseMode?'Live travel from motor pulses':'Live DRO position';
 el('travel').textContent=Number.isFinite(travel)?travel.toFixed(pulseMode?3:2)+' mm':'—';
}
async function pollLive(){
 try{
  const response=await fetch('/api/live',{cache:'no-store',signal:AbortSignal.timeout(1800)});
  if(!response.ok)throw Error();
  renderLive(await response.json());
 }catch{renderLive(null)}
 finally{setTimeout(pollLive,200)}
}
pollLive();
new ResizeObserver(()=>{drawChart('force-chart',false);drawChart('stress-chart',true);}).observe(el('force-chart'));
renderPresetLibrary();fillPresetEditor();setSetupView('setup');syncInputs();render();pollController();setInterval(pollController,1000);
})();
