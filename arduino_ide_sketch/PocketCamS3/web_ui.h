#pragma once
#include <pgmspace.h>

// Compact Y2K mobile web UI served directly by the ESP32-S3 at http://192.168.4.1
static const char POCKETCAM_INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>PocketCam S3</title>
<style>
  *{box-sizing:border-box;margin:0;padding:0}
  body{background:#0f1012;color:#f3f4f6;font-family:system-ui,-apple-system,sans-serif;padding:12px}
  header{display:flex;justify-content:space-between;align-items:center;padding-bottom:10px;border-bottom:1px solid #2b2e35;margin-bottom:12px}
  h1{font-size:17px;letter-spacing:-0.02em}
  .meta{font-family:ui-monospace,monospace;font-size:12px;color:#9ca3af}
  .vf{position:relative;width:100%;aspect-ratio:4/3;background:#07080a;border:1px solid #2b2e35;border-radius:10px;overflow:hidden}
  .vf img,.vf canvas{width:100%;height:100%;object-fit:cover;display:block}
  .stamp{position:absolute;right:12px;bottom:10px;font-family:ui-monospace,monospace;font-weight:700;font-size:15px;color:#ff9d1c;text-shadow:0 0 8px rgba(255,100,0,.85);pointer-events:none}
  .row{display:flex;gap:8px;margin-top:10px;flex-wrap:wrap}
  button{background:#1c1f26;color:#f3f4f6;border:1px solid #323640;border-radius:8px;padding:10px 14px;font-size:13px;font-weight:600;cursor:pointer}
  button.primary{background:#ff9d1c;color:#111;border-color:#ff9d1c;flex:1}
  button.rec{background:#ef4444;color:#fff;border-color:#ef4444}
  button.active{border-color:#ff9d1c;color:#ff9d1c}
  h2{font-size:14px;margin:18px 0 8px;color:#d1d5db}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(130px,1fr));gap:8px}
  .card{background:#181a1f;border:1px solid #2a2d34;border-radius:8px;overflow:hidden}
  .card img{width:100%;aspect-ratio:4/3;object-fit:cover;display:block}
  .card-foot{display:flex;justify-content:space-between;align-items:center;padding:6px 8px;font-family:ui-monospace,monospace;font-size:11px;color:#9ca3af}
  .card-foot a,.card-foot button{background:none;border:none;color:#ff9d1c;padding:2px 4px;font-size:11px;text-decoration:none}
  .card-foot button{color:#f87171}
  .msg{font-family:ui-monospace,monospace;font-size:12px;color:#ff9d1c;margin-top:8px;min-height:18px}
</style>
</head>
<body>
<header>
  <h1>PocketCam S3</h1>
  <div class="meta" id="statusTxt">Loading...</div>
</header>
<div class="vf">
  <img id="live" src="/stream" alt="Live stream" crossorigin="anonymous">
  <div class="stamp" id="stampTxt"></div>
</div>
<div class="row">
  <button class="primary" id="btnSnap">Capture Still</button>
  <button id="btnBurst">Burst x3</button>
  <button id="btnRec">Record Video</button>
</div>
<div class="row" id="filters"></div>
<div class="row">
  <button id="btnStamp">Date Stamp: ON</button>
  <button id="btnRefresh">Refresh Roll</button>
</div>
<div class="msg" id="msg"></div>
<h2>Camera Roll</h2>
<div class="grid" id="grid"></div>
<script>
const FILTERS=[
  {id:0,name:'CCD',css:'contrast(1.08) saturate(0.96) hue-rotate(-3deg)'},
  {id:1,name:'VVD',css:'contrast(1.15) saturate(1.38) brightness(1.05)'},
  {id:2,name:'VHS',css:'contrast(1.02) sepia(0.32) saturate(0.85)'},
  {id:3,name:'B&W',css:'grayscale(1) contrast(1.28)'},
  {id:4,name:'NGT',css:'grayscale(1) sepia(1) hue-rotate(68deg) saturate(3) contrast(1.2)'}
];
let curFilter=0,stampOn=true,recorder=null,recChunks=[];
const live=document.getElementById('live'),msg=document.getElementById('msg');
function tickStamp(){
  const d=new Date();
  const s="'"+String(d.getFullYear()).slice(-2)+" "+String(d.getMonth()+1).padStart(2,'0')+" "+String(d.getDate()).padStart(2,'0');
  document.getElementById('stampTxt').textContent=stampOn?s:'';
}
tickStamp();setInterval(tickStamp,1000);
function setFilter(idx){
  curFilter=idx;
  live.style.filter=FILTERS[idx].css;
  document.querySelectorAll('#filters button').forEach((b,i)=>b.classList.toggle('active',i===idx));
  fetch('/api/filter?id='+idx).catch(()=>{});
}
const fbox=document.getElementById('filters');
FILTERS.forEach(f=>{
  const b=document.createElement('button');
  b.textContent=f.name;
  b.onclick=()=>setFilter(f.id);
  fbox.appendChild(b);
});
setFilter(0);
document.getElementById('btnStamp').onclick=e=>{
  stampOn=!stampOn;
  e.target.textContent='Date Stamp: '+(stampOn?'ON':'OFF');
  tickStamp();
};
document.getElementById('btnSnap').onclick=async()=>{
  msg.textContent='Capturing...';
  const r=await fetch('/api/capture',{method:'POST'});
  const j=await r.json();
  msg.textContent=j.ok?('Saved '+j.name):'Capture failed';
  loadRoll();loadStatus();
};
document.getElementById('btnBurst').onclick=async()=>{
  msg.textContent='Burst capturing...';
  const r=await fetch('/api/burst',{method:'POST'});
  const j=await r.json();
  msg.textContent=j.ok?('Burst saved ('+j.count+' frames)'):'Burst failed';
  loadRoll();loadStatus();
};
document.getElementById('btnRec').onclick=e=>{
  if(recorder){recorder.stop();recorder=null;e.target.textContent='Record Video';e.target.classList.remove('rec');return;}
  const c=document.createElement('canvas');c.width=640;c.height=480;const ctx=c.getContext('2d');
  recChunks=[];
  const draw=()=>{
    if(!recorder)return;
    ctx.filter=FILTERS[curFilter].css;
    ctx.drawImage(live,0,0,640,480);
    ctx.filter='none';
    if(stampOn){ctx.font='bold 24px monospace';ctx.fillStyle='#ff9d1c';ctx.textAlign='right';ctx.fillText(document.getElementById('stampTxt').textContent,620,460);}
    requestAnimationFrame(draw);
  };
  const stream=c.captureStream(12);
  recorder=new MediaRecorder(stream,{mimeType:'video/webm'});
  recorder.ondataavailable=ev=>{if(ev.data.size)recChunks.push(ev.data);};
  recorder.onstop=()=>{
    const blob=new Blob(recChunks,{type:'video/webm'});
    const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='pocketcam-'+Date.now()+'.webm';a.click();
    msg.textContent='Video clip downloaded';
  };
  recorder.start();draw();
  e.target.textContent='Stop Recording';e.target.classList.add('rec');
  msg.textContent='Recording WebM...';
};
document.getElementById('btnRefresh').onclick=()=>{loadRoll();loadStatus();};
async function loadStatus(){
  try{
    const j=await (await fetch('/api/status')).json();
    document.getElementById('statusTxt').textContent=j.photos+' shots · '+Math.round((j.freeBytes/1024))+'KB free · '+j.batteryPct+'%';
  }catch{document.getElementById('statusTxt').textContent='Offline';}
}
async function loadRoll(){
  try{
    const list=await (await fetch('/api/photos')).json();
    const g=document.getElementById('grid');g.innerHTML='';
    list.forEach(item=>{
      const d=document.createElement('div');d.className='card';
      d.innerHTML='<img src="/api/photo?name='+encodeURIComponent(item.name)+'" loading="lazy"><div class="card-foot"><a download="'+item.name+'" href="/api/photo?name='+encodeURIComponent(item.name)+'">Save</a><button data-n="'+item.name+'">Del</button></div>';
      d.querySelector('button').onclick=async()=>{await fetch('/api/delete?name='+encodeURIComponent(item.name),{method:'DELETE'});loadRoll();loadStatus();};
      g.appendChild(d);
    });
  }catch{}
}
loadStatus();loadRoll();
</script>
</body>
</html>
)rawliteral";
