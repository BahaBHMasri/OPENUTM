'use strict';
// CSV quoting and chart scaling follow the ESP32 console.
function parseCsv(text) {
  text = text.replace(/^\uFEFF/, '');
  const first = text.split(/\r?\n/).find(line => line.trim() && !/^\s*"?#/.test(line)) || '';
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
function chartDisplayPoints(points,buckets=600){
 if(points.length<=buckets)return points;
 const selected=new Set([0,points.length-1]),step=Math.ceil(points.length/buckets);
 for(let i=0;i<points.length;i+=step){let lo=i,hi=i;const end=Math.min(i+step,points.length);
  for(let j=i+1;j<end;j++){if(points[j].y<points[lo].y)lo=j;if(points[j].y>points[hi].y)hi=j;}
  selected.add(i);selected.add(lo);selected.add(hi);selected.add(end-1);
 }
 return [...selected].sort((a,b)=>a-b).map(i=>points[i]);
}
const el = id => document.getElementById(id);
const fields = {
  time_s: 'Time (s)', force_n: 'Force (N)', displacement_mm: 'Travel (mm)',
  stress_mpa: 'Stress (MPa)', strain_percent: 'Strain (%)', frame_id: 'Frame',
  adc_counts: 'ADC counts', dro_counts: 'DRO counts', dro_mm: 'DRO (mm)',
  left_pulses: 'Left pulses', right_pulses: 'Right pulses'
};
const required = ['time_s', 'force_n', 'displacement_mm'];
let test, selected = 0, raw = false;
const plots = new Map();

function decode(text) {
  let settings = {}, kind = '', header;
  const samples = [], metadata = [];
  for (const row of parseCsv(text)) {
    const key = row[0].trim();
    if (key.startsWith('#')) {
      if (key === '# settings') {
        settings = JSON.parse(row[1]);
        if (!settings || typeof settings !== 'object' || Array.isArray(settings)) throw Error('Invalid test settings.');
      }
      if (key !== '# settings') metadata.push([key.slice(1).trim(),row.slice(1).join(', ')]);
      if (key === '# data_kind') kind = row[1];
      continue;
    }
    if (!header) {
      header = row.map(s => s.trim().toLowerCase());
      if (required.some(k => !header.includes(k))) throw Error('Expected time_s, force_n and displacement_mm columns.');
      if (new Set(header).size !== header.length) throw Error('Duplicate column names.');
      continue;
    }
    const sample = Object.create(null);
    if (row.length !== header.length) throw Error('Incomplete measurement row ' + (samples.length + 1));
    header.forEach((key, i) => {
      if (!Object.hasOwn(fields, key)) { sample[key]=row[i]; return; }
      const cell = row[i].trim();
      const value = cell ? Number(cell) : null;
      if (value === null ? required.includes(key) : !Number.isFinite(value)) throw Error('Invalid ' + key + ' in measurement ' + (samples.length + 1));
      sample[key] = value;
    });
    if (samples.length >= 200000) throw Error('Maximum file size is 200,000 measurements.');
    if (sample.time_s < 0 || (samples.length && sample.time_s < samples.at(-1).time_s)) throw Error('Timestamps must be nonnegative and ordered.');
    samples.push(sample);
  }
  if (!samples.length) throw Error('No measurements found.');
  return {settings, kind, samples, header, metadata};
}

function fmt(value, digits = 3) {
  return value == null ? '—' : Number(value.toFixed(digits)).toLocaleString(undefined, {maximumFractionDigits: digits});
}

function draw(id, xKey, yKey) {
  const svg = el(id), width = svg.getBoundingClientRect().width;
  if (!width) return;
  const points = test.samples.map((s, i) => ({x:s[xKey], y:s[yKey], i}));
  const valid = points.filter(p => p.x != null && p.y != null);
  const xa = chartAxis(valid.map(p => p.x)), ya = chartAxis(valid.map(p => p.y));
  const x = v => 55 + (v-xa.min)/(xa.max-xa.min)*(width-70);
  const y = v => 206 - (v-ya.min)/(ya.max-ya.min)*195;
  const grid = ya.ticks.map(v => `<line x1="55" x2="${width-15}" y1="${y(v)}" y2="${y(v)}" stroke="var(--line)"/><text x="50" y="${y(v)+4}" text-anchor="end">${axisLabel(v,ya.step)}</text>`).join('');
  const ticks = xa.ticks.map(v => `<text x="${x(v)}" y="229" text-anchor="middle">${axisLabel(v,xa.step)}</text>`).join('');
  const coords = valid.map(p => ({x:x(p.x), y:y(p.y), i:p.i}));
  plots.set(id, coords);
  const path = chartDisplayPoints(coords).map((p,i) => (i?'L':'M') + p.x.toFixed(2)+' '+p.y.toFixed(2)).join(' ');
  svg.innerHTML = grid + ticks + `<path d="${path}" fill="none" stroke="var(--teal)" stroke-width="2"/><circle r="5" fill="var(--teal)" visibility="hidden"/>`;
}

function inspect(index) {
  selected = index;
  const row = test.samples[index];
  el('sample').value = index;
  el('point-label').textContent = 'Sample ' + (index+1) + ' / ' + test.samples.length;
  el('point-data').textContent = [fmt(row.time_s,4)+' s', fmt(row.force_n)+' N', fmt(row.displacement_mm)+' mm', 'Frame '+fmt(row.frame_id)].join(' · ');
  for (const [id, coords] of plots) {
    const p = coords[index]?.i === index ? coords[index] : coords.find(p => p.i === index);
    const dot = el(id).querySelector('circle');
    dot.setAttribute('visibility', p ? 'visible' : 'hidden');
    if (p) { dot.setAttribute('cx',p.x); dot.setAttribute('cy',p.y); }
  }
  const keys = (raw ? ['time_s','adc_counts','dro_counts','dro_mm','left_pulses','right_pulses','frame_id'] :
    [...required,'stress_mpa','strain_percent','frame_id']).filter(k => test.header.includes(k));
  if (!raw) keys.push(...test.header.filter(k=>!Object.hasOwn(fields,k)));
  const columnNames=keys.map(k=>Object.hasOwn(fields,k)?fields[k]:k);
  const makeRow=(cells,tag,active=false)=>{
    const tr=document.createElement('tr');
    if (active) tr.className='selected';
    for (const value of cells) {
      const cell=document.createElement(tag);
      cell.textContent=value??'—'; tr.append(cell);
    }
    return tr;
  };
  el('columns').replaceChildren(makeRow(columnNames,'th'));
  const start=Math.max(0,Math.min(index-3,test.samples.length-7));
  el('records').replaceChildren(...test.samples.slice(start,start+7).map((r,i)=>
    makeRow(keys.map(k=>r[k]),'td',start+i===index)));

}

function redraw() {
  if (!test) return;
  draw('force-chart','displacement_mm','force_n');
  draw('stress-chart','strain_percent','stress_mpa');
  inspect(selected);
}

const methods = {
  tensile: ['Tensile','Tensile','Gauge length','ISO 527-2:2025'],
  compression: ['Compression','Compressive','Initial height','ISO 604:2002'],
  bend: ['3-point bend','Flexural','Support span','ISO 178:2019']
};
const positive = n => Number.isFinite(n) && n > 0;
const withUnit = (n,unit) => Number.isFinite(n) ? fmt(n,5)+' '+unit : null;
function sectionArea(s) {
  if (s.shape === 'rectangle' && positive(s.width) && positive(s.thickness)) return s.width*s.thickness;
  if (s.shape === 'cylinder' && positive(s.diameter)) return Math.PI*s.diameter**2/4;
  return null;
}

// Match controller readings() for any missing derived values. Saved values take priority.
function completeMeasurements(test) {
  const s=test.settings;
  if (!Object.hasOwn(methods,s.type)) return;
  const area=sectionArea(s), length=positive(s.length) ? s.length : null;
  let stressFactor=area ? 1/area : null;
  let strainFactor=length ? 100/length : null;
  if (s.type==='bend') {
    const depth=s.shape==='cylinder'?s.diameter:s.shape==='rectangle'?s.thickness:null;
    stressFactor=length && area ? (s.shape==='cylinder'?8*length/(Math.PI*depth**3):3*length/(2*s.width*depth**2)) : null;
    strainFactor=length && positive(depth) ? 600*depth/length**2 : null;
  }
  const derived=new Set();
  for (const r of test.samples) {
    for (const [key,factor,reading] of [['stress_mpa',stressFactor,r.force_n],['strain_percent',strainFactor,r.displacement_mm]]) {
      if (r[key]==null && factor!=null && Number.isFinite(reading*factor)) {
        r[key]=reading*factor;
        derived.add(key);
      }
    }
  }
  for (const k of derived) if (!test.header.includes(k)) test.header.push(k);
  return [...derived].map(k=>fields[k]).join(', ');
}

function displayValue(v) {
  if (v == null || v==='') return 'Not recorded';
  return typeof v==='object' ? JSON.stringify(v) : String(v);
}
function info(id,rows) {
  const list=el(id);
  list.replaceChildren();
  for (const [k,v] of rows) {
    const div=document.createElement('div'), dt=document.createElement('dt'), dd=document.createElement('dd');
    dt.textContent=k; dd.textContent=displayValue(v); div.append(dt,dd); list.append(div);
  }
}
function configuration(name,s,m) {
  const method=[['Test type',m?.[0] ?? s.type],['Standard / procedure',s.standardName || (s.standard==='iso'?m?.[3]:s.standard==='none'?'Custom test':s.standard)]];
  const machine=[['Travel speed',withUnit(s.standard==='none'?s.speed:s.standardSpeed??s.speed,'mm/min')],
    ['Requested sampling rate',withUnit(s.sampleRate,'Hz')],['Displacement source',({dro:'DRO',pulses:'Motor pulses'})[s.positionSource] ?? s.positionSource],
    ['Cameras',s.camerasEnabled==null?null:s.camerasEnabled?'Enabled':'Disabled']];
  if (s.loadCell) machine.push(['Load cell',s.loadCell],['Rated capacity',withUnit(s.cellCapacityKg,'kg')],['Force limit',withUnit(s.forceLimitN,'N')],['Calibration',s.forceModel||s.cellCalibrationDate],['Counts per newton',s.countsPerN]);
  if (s.camerasEnabled || s.capture!=null) machine.push(['Capture interval setting',withUnit(s.capture,'s')]);
  method.push(['Endpoint source',s.targetSource]);
  const target=s.targetSource==='preset' ? (s.standardStrain!=null && positive(s.length)?s.length*s.standardStrain/100:s.standardDisplacement) : s.targetDisplacement;
  method.push(['Target travel',withUnit(target,'mm')]);
  if (s.standardStrain!=null) method.push(['Preset strain',withUnit(s.standardStrain,'%')]);
  const specimen=[['Specimen ID',s.specimen],['Cross-section',({rectangle:'Rectangular',cylinder:'Circular'})[s.shape] ?? s.shape]];
  if (s.shape==='cylinder') specimen.push(['Diameter',withUnit(s.diameter,'mm')]);
  if (s.shape==='rectangle') specimen.push(['Width',withUnit(s.width,'mm')],[s.type==='bend'?'Bending depth':'Thickness',withUnit(s.thickness,'mm')]);
  specimen.push([m?.[2]??'Reference length',withUnit(s.length,'mm')],['Original area',withUnit(sectionArea(s),'mm²')]);
  info('method-info',method); info('machine-info',machine); info('specimen-info',specimen);
  // The configuration cards already describe these settings and their active presets.
  const covered = new Set(['loadCell','forceModel','cellCapacityKg','forceLimitN','cellCalibrationDate','countsPerN','type','standard','standardName','speed','standardSpeed','sampleRate',
    'positionSource','camerasEnabled','capture','targetSource','targetDisplacement','standardStrain',
    'standardDisplacement','specimen','shape','diameter','width','thickness','length']);
  const extras = [];
  extras.push(['File',name]);
  const sourceDescription = {dro:'DRO travel estimate',pulses:'Motor pulse travel estimate'}[s.positionSource];
  for (const [key,value] of [...test.metadata,...Object.entries(s)]) {
    if (covered.has(key) || value == null || value === '') continue;
    if (key === 'data_kind' && ['simulated','measured'].includes(value)) continue;
    if (key === 'strain_source' && value === sourceDescription) continue;
    extras.push([key === 'material-test-console' ? 'CSV format version' : key,value]);
  }
  info('extra-info',extras);
}

function show(name) {
  const {settings:s, samples} = test;
  selected = 0;
  el('review').hidden = false;
  el('source').textContent = test.kind === 'simulated' ? 'Saved simulation' : 'Saved test';
  el('title').textContent = s.specimen || name;
  const m=Object.hasOwn(methods,s.type)?methods[s.type]:null;
  const derived=completeMeasurements(test);
  configuration(name,s,m);
  const bending=s.type==='bend', label=m?.[1]??'Engineering';
  el('results-title').textContent=(m?.[0]??'Test')+' results';
  el('force-title').textContent=bending?'Load–deflection':'Force–displacement';
  el('travel-axis').textContent=bending?'Estimated deflection from travel (mm)':'Crosshead displacement (mm)';
  el('stress-axis').textContent=label+' stress (MPa)';
  el('strain-axis').textContent='Estimated '+label.toLowerCase()+' strain (%)';
  const peak = samples.reduce((a,b)=>Math.abs(b.force_n)>Math.abs(a.force_n)?b:a);
  const metrics = [[m?'Peak '+(bending?'bending':label.toLowerCase())+' load':'Peak force',fmt(Math.abs(peak.force_n))+' N'],[bending?'Deflection at peak load':'Travel at peak load',fmt(peak.displacement_mm)+' mm'],
    ['Recorded duration',fmt(samples.at(-1).time_s-samples[0].time_s,4)+' s'],['Samples',samples.length.toLocaleString()]];
  for (const [key,metricLabel,unit] of [['stress_mpa','Peak '+label.toLowerCase()+' stress','MPa'],['strain_percent','Maximum '+label.toLowerCase()+' strain','%']]) {
    const maximum = samples.reduce((m,r) => r[key] == null ? m : Math.max(m ?? 0, Math.abs(r[key])), null);
    if (maximum !== null) metrics.push([metricLabel,fmt(maximum)+' '+unit]);
  }
  const maxTravel=samples.reduce((maximum,r)=>Math.max(maximum,Math.abs(r.displacement_mm)),0);
  metrics.push([bending?'Maximum deflection':'Maximum travel',fmt(maxTravel)+' mm']);
  el('metrics').innerHTML = metrics.map(([k,v])=>'<div><span>'+k+'</span><strong>'+v+'</strong></div>').join('');
  el('stress-title').textContent = label+' stress–strain';
  const hasStress = samples.some(r=>r.stress_mpa != null && r.strain_percent != null);
  el('stress-chart').closest('section').hidden = !hasStress;
  el('feedback').textContent = hasStress ? (derived?'Missing engineering values calculated from recorded geometry: '+derived+'.':'') : 'Stress and strain were not recorded together in this file.';
  el('sample').max = samples.length-1;
  el('raw').disabled = !test.header.some(k=>['adc_counts','dro_counts','dro_mm','left_pulses','right_pulses'].includes(k));
  raw = false;
  el('raw').setAttribute('aria-pressed','false');
  el('processed').setAttribute('aria-pressed','true');
  plots.clear();
  redraw();
}

el('open').onclick = () => el('file').click();
el('file').onchange = async () => {
  const file = el('file').files[0];
  if (!file) return;
  el('open').disabled = true;
  try {
    if (file.size > 50*1024*1024) throw Error('Choose a CSV smaller than 50 MB.');
    test = decode(await file.text());
    show(file.name);
  } catch (error) {
    el('feedback').textContent = 'Could not open '+file.name+'. '+error.message;
  } finally {
    el('open').disabled = false;
    el('file').value = '';
  }
};
el('sample').oninput = e => inspect(Number(e.target.value));
for (const id of ['raw','processed']) el(id).onclick = () => {
  raw = id === 'raw';
  el('raw').setAttribute('aria-pressed',String(raw));
  el('processed').setAttribute('aria-pressed',String(!raw));
  inspect(selected);
};
for (const id of ['force-chart','stress-chart']) {
  const chart = el(id);
  chart.onpointermove = chart.onpointerdown = e => {
    const points = plots.get(id);
    if (!points?.length) return;
    const rect = chart.getBoundingClientRect();
    const distance = p => (p.x-e.clientX+rect.left)**2+(p.y-e.clientY+rect.top)**2;
    inspect(points.reduce((a,b)=>distance(b)<distance(a)?b:a).i);
  };
}
// Draw the report figures in paper coordinates so their scale is independent of the screen.
function reportFigure(title, xKey, yKey, xLabel, yLabel) {
  const points = test.samples.filter(r => Number.isFinite(r[xKey]) && Number.isFinite(r[yKey]))
    .map(r => ({x:r[xKey], y:r[yKey]}));
  if (!points.length) return '';
  const xa = chartAxis(points.map(p=>p.x),4), ya = chartAxis(points.map(p=>p.y),4);
  const left=57, right=346, top=19, bottom=166;
  const x = value => left+(right-left)*(value-xa.min)/(xa.max-xa.min);
  const y = value => bottom-(bottom-top)*(value-ya.min)/(ya.max-ya.min);
  const path = chartDisplayPoints(points).map((p,i)=>(i?'L':'M')+x(p.x).toFixed(2)+' '+y(p.y).toFixed(2)).join(' ');
  const horizontal = ya.ticks.map(v=>`<path d="M${left} ${y(v)}H${right}" stroke="#d1d8d9"/><text x="${left-5}" y="${y(v)+4}" text-anchor="end">${axisLabel(v,ya.step)}</text>`).join('');
  const ticks = xa.ticks.map(v=>`<text x="${x(v)}" y="${bottom+15}" text-anchor="middle">${axisLabel(v,xa.step)}</text>`).join('');
  const mark = points.length===1 ? `<circle cx="${x(points[0].x)}" cy="${y(points[0].y)}" r="2.5"/>` : '';
  return `<figure><h3>${reportText(title)}</h3><svg viewBox="0 0 375 207" role="img" aria-label="${reportText(title)}"><text x="${left}" y="10">${reportText(yLabel)}</text>${horizontal}${ticks}<path d="${path}" fill="none" stroke="#16575a" stroke-width="2"/>${mark}<text x="201" y="202" text-anchor="middle">${reportText(xLabel)}</text></svg></figure>`;
}
function reportText(value) {
  return String(value).replace(/[&<>"']/g, ch=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
}
function buildPrintDocument() {
  const title = el('title').textContent, text = reportText;
  const rows = id => [...el(id).children].map(row=>
    '<tr><th>'+text(row.children[0].textContent)+'</th><td>'+text(row.children[1].textContent)+'</td></tr>').join('');
  const section = (heading,id) => '<section><h2>'+text(heading)+'</h2><table>'+rows(id)+'</table></section>';
  const figures = reportFigure(el('force-title').textContent,'displacement_mm','force_n',el('travel-axis').textContent,'Force (N)')+
    reportFigure(el('stress-title').textContent,'strain_percent','stress_mpa',el('strain-axis').textContent,el('stress-axis').textContent);
  return `<!doctype html><html lang="en"><meta charset="utf-8"><title>${text(title)} — OpenUTM test report</title>
<style>
@page{size:A4 portrait;margin:14mm}
*{box-sizing:border-box}body{margin:0;color:#182929;background:white;font:10pt/1.32 Arial,sans-serif}
main{max-width:182mm;margin:auto}header{border-bottom:2pt solid #234e50;padding-bottom:3mm}
header p{margin:0;color:#34595a;font-weight:bold}h1{margin:1mm 0;font-size:19pt;overflow-wrap:anywhere}
h2{font-size:11pt;margin:4mm 0 1mm;color:#234e50;break-after:avoid}h3{font-size:10pt;margin:0 0 1mm}
table{width:100%;border-collapse:collapse;table-layout:fixed}td,th{padding:.8mm 1mm;border-bottom:.5pt solid #d1d8d9;overflow-wrap:anywhere;vertical-align:top;text-align:left}
th{font-weight:normal;color:#344746}td{font-weight:600}tr,figure{break-inside:avoid}
.pair{display:table;width:100%;table-layout:fixed}.half,figure{display:table-cell;width:50%;vertical-align:top}
.half:first-child,figure:first-child{padding-right:3mm}.half+.half,figure+figure{padding-left:3mm}
figure{margin:0}figure:only-child{width:100%}svg{width:100%;height:auto;display:block;max-height:55mm}svg text{font:11px Arial,sans-serif;fill:#202d2e}
.charts{break-inside:avoid}small{font-size:9pt;color:#344746}.tools{margin:12px auto;max-width:182mm}
button{padding:8px 12px;cursor:pointer}@media screen{body{padding:16px}}@media print{.tools{display:none}}
</style><div class="tools"><button type="button" onclick="window.print()">Print / save PDF</button></div>
<main><header><p>OpenUTM · Material test report</p><h1>${text(title)}</h1><small>${text(el('source').textContent)}</small></header>
<div class="pair"><div class="half">${section('Test method','method-info')}${section('Specimen info','specimen-info')}</div>
<div class="half">${section('Machine settings','machine-info')}${section(el('results-title').textContent,'metrics')}</div></div>
<section class="charts"><h2>Test curves</h2><div class="pair">${figures}</div></section>
${section('Export details','extra-info')}</main></html>`;
}
function exportPdf() {
  const report = window.open('','_blank');
  if (!report) {
    el('feedback').textContent='Allow pop-ups for the viewer to open the PDF report.';
    return;
  }
  report.opener=null;
  report.document.open();
  report.document.write(buildPrintDocument());
  report.document.close();
  report.focus();
  report.requestAnimationFrame(()=>report.requestAnimationFrame(()=>report.print()));
}

el('print').onclick = exportPdf;
new ResizeObserver(redraw).observe(el('force-chart'));

// Show the review layout on first open with clearly identified simulated data.
test = decode("# data_kind,simulated\n# settings,\"{\"\"type\"\":\"\"compression\"\",\"\"shape\"\":\"\"rectangle\"\",\"\"width\"\":10,\"\"thickness\"\":4,\"\"length\"\":50,\"\"specimen\"\":\"\"Demo compression test\"\",\"\"standard\"\":\"\"none\"\",\"\"speed\"\":12,\"\"sampleRate\"\":1,\"\"camerasEnabled\"\":false,\"\"positionSource\"\":\"\"dro\"\",\"\"targetSource\"\":\"\"manual\"\",\"\"targetDisplacement\"\":0.8}\"\ntime_s,force_n,displacement_mm,stress_mpa,strain_percent\n0,0,0,0,0\n1,10,0.2,0.25,0.4\n2,21,0.4,0.525,0.8\n3,32,0.6,0.8,1.2\n4,25,0.8,0.625,1.6\n");
show('Demo compression test');
el('feedback').textContent = 'Previewing simulated measurements. Choose Import test to review your own run.';
