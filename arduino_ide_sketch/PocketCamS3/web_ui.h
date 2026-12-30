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
  header{display:flex;justify-content:space-between;align-items:center;padding-bottom:10px;border-bottom:1px solid #2b2e35;margin-bottom:12px;gap:8px}
  h1{font-size:17px;letter-spacing:-0.02em;white-space:nowrap}
  .meta{font-family:ui-monospace,monospace;font-size:11px;color:#9ca3af;text-align:right}
  .vf{position:relative;width:100%;aspect-ratio:4/3;background:#07080a;border:1px solid #2b2e35;border-radius:10px;overflow:hidden;display:flex;align-items:center;justify-content:center}
  .vf.portrait{aspect-ratio:3/4;max-width:340px;margin:0 auto}
  .vf img{max-width:100%;max-height:100%;width:100%;height:100%;object-fit:contain;display:block;transition:transform .15s ease}
  .stamp{position:absolute;right:12px;bottom:10px;font-family:ui-monospace,monospace;font-weight:700;font-size:15px;color:#ff9d1c;text-shadow:0 0 8px rgba(255,100,0,.85);pointer-events:none}
  .row{display:flex;gap:8px;margin-top:10px;flex-wrap:wrap;align-items:center}
  .lbl{font-family:ui-monospace,monospace;font-size:11px;color:#9ca3af;min-width:26px}
  button{background:#1c1f26;color:#f3f4f6;border:1px solid #323640;border-radius:8px;padding:9px 12px;font-size:13px;font-weight:600;cursor:pointer}
  button.sm{padding:6px 10px;font-size:12px}
  button.primary{background:#ff9d1c;color:#111;border-color:#ff9d1c;flex:1}
  button.rec{background:#ef4444;color:#fff;border-color:#ef4444}
  button.active{border-color:#ff9d1c;color:#ff9d1c}
  button:disabled{opacity:.55;cursor:wait}
  h2{font-size:14px;margin:18px 0 8px;color:#d1d5db}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(130px,1fr));gap:8px}
  .card{background:#181a1f;border:1px solid #2a2d34;border-radius:8px;overflow:hidden}
  .card-img{background:#07080a;aspect-ratio:4/3;display:flex;align-items:center;justify-content:center;overflow:hidden}
  .card-img.portrait{aspect-ratio:3/4}
  .card-img img{width:100%;height:100%;object-fit:contain;display:block}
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
<div class="vf" id="vfBox">
  <img id="live" alt="Live stream" crossorigin="anonymous">
  <div class="stamp" id="stampTxt"></div>
</div>
<div class="row">
  <button class="primary" id="btnSnap">Capture Still</button>
  <button id="btnBurst">Burst</button>
  <button id="btnRec">Record Video</button>
</div>
<div class="row" id="filters"></div>
<div class="row">
  <span class="lbl">EV</span>
  <div id="evBox" style="display:flex;gap:5px"></div>
</div>
<div class="row">
  <button class="sm" id="btnStreamRes">Stream: Fast 320p</button>
  <button class="sm" id="btnRot">Rot: 0&deg;</button>
  <button class="sm" id="btnFlip">Flip 180&deg;</button>
  <button class="sm" id="btnStamp">Stamp: ON</button>
  <button class="sm" id="btnRefresh">Refresh Roll</button>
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
let curFilter=0,curEv=1,vflip=1,hmirror=1,stampOn=true,streamRes='qvga',viewRot=0;
let recorder=null,recChunks=[],recTimer=null,recStarted=0,recMime='video/webm',recExt='webm',busy=false;
try{viewRot=parseInt(localStorage.getItem('pcam_rot')||'0',10)||0;}catch{}
if(![0,90,180,270].includes(viewRot))viewRot=0;
const live=document.getElementById('live'),vfBox=document.getElementById('vfBox'),msg=document.getElementById('msg');

function sleep(ms){return new Promise(r=>setTimeout(r,ms));}
function startStream(){
  if(busy)return;
  live.src='/stream?res='+streamRes+'&t='+Date.now();
}
function stopStream(){
  live.removeAttribute('src');
}
async function withPausedStream(fn){
  if(recorder){msg.textContent='Stop recording first';return;}
  busy=true;
  stopStream();
  await sleep(140);
  try{return await fn();}
  finally{busy=false;startStream();}
}
function applyRotationUI(){
  const sideways=(viewRot===90||viewRot===270);
  vfBox.classList.toggle('portrait',sideways);
  live.style.transform='rotate('+viewRot+'deg)'+(sideways?' scale(0.75)':'');
  document.getElementById('btnRot').textContent='Rot: '+viewRot+'°';
  document.querySelectorAll('.card-img').forEach(el=>{
    el.classList.toggle('portrait',sideways);
    const img=el.querySelector('img');
    if(img)img.style.transform='rotate('+viewRot+'deg)'+(sideways?' scale(0.75)':'');
  });
}
function tickStamp(){
  const d=new Date();
  const s="'"+String(d.getFullYear()).slice(-2)+" "+String(d.getMonth()+1).padStart(2,'0')+" "+String(d.getDate()).padStart(2,'0');
  document.getElementById('stampTxt').textContent=stampOn?s:'';
}
tickStamp();setInterval(tickStamp,1000);

function renderFilterButtons(){
  const fbox=document.getElementById('filters');fbox.innerHTML='';
  FILTERS.forEach(f=>{
    const b=document.createElement('button');
    b.className='sm'+(f.id===curFilter?' active':'');
    b.textContent=f.name;
    b.onclick=()=>setFilter(f.id);
    fbox.appendChild(b);
  });
}
function renderEvButtons(){
  const ebox=document.getElementById('evBox');ebox.innerHTML='';
  [-2,-1,0,1,2].forEach(ev=>{
    const b=document.createElement('button');
    b.className='sm'+(ev===curEv?' active':'');
    b.textContent=ev>0?('+'+ev):String(ev);
    b.onclick=()=>setEv(ev);
    ebox.appendChild(b);
  });
}
async function setFilter(idx,sync){
  curFilter=idx;
  live.style.filter=FILTERS[idx].css;
  renderFilterButtons();
  if(sync!==false){
    await withPausedStream(async()=>{
      await fetch('/api/filter?id='+idx).catch(()=>{});
      msg.textContent='Filter: '+FILTERS[idx].name;
    });
  }
}
async function setEv(ev){
  curEv=ev;
  renderEvButtons();
  await withPausedStream(async()=>{
    await fetch('/api/exposure?ev='+ev).catch(()=>{});
    msg.textContent='Exposure EV '+(ev>0?'+'+ev:ev);
  });
}
document.getElementById('btnStreamRes').onclick=e=>{
  streamRes=streamRes==='qvga'?'vga':'qvga';
  e.target.textContent=streamRes==='qvga'?'Stream: Fast 320p':'Stream: Crisp 480p';
  stopStream();
  setTimeout(startStream,120);
};
document.getElementById('btnRot').onclick=()=>{
  viewRot=(viewRot+90)%360;
  try{localStorage.setItem('pcam_rot',String(viewRot));}catch{}
  applyRotationUI();
  msg.textContent='Preview rotation: '+viewRot+'° (saved on phone)';
};
document.getElementById('btnFlip').onclick=async()=>{
  vflip=vflip?0:1;
  hmirror=hmirror?0:1;
  await withPausedStream(async()=>{
    await fetch('/api/orient?vflip='+vflip+'&hmirror='+hmirror).catch(()=>{});
    msg.textContent='Sensor 180° flip updated (vflip='+vflip+', hmirror='+hmirror+')';
  });
};
document.getElementById('btnStamp').onclick=e=>{
  stampOn=!stampOn;
  e.target.textContent='Stamp: '+(stampOn?'ON':'OFF');
  tickStamp();
};
document.getElementById('btnSnap').onclick=async e=>{
  e.target.disabled=true;
  msg.textContent='Capturing...';
  await withPausedStream(async()=>{
    try{
      const j=await (await fetch('/api/capture',{method:'POST'})).json();
      msg.textContent=j.ok?('Saved '+j.name+(j.w?' ('+j.w+'×'+j.h+')':'')):'Capture failed';
      await loadRoll();await loadStatus();
    }catch{msg.textContent='Capture error';}
  });
  e.target.disabled=false;
};
document.getElementById('btnBurst').onclick=async e=>{
  e.target.disabled=true;
  msg.textContent='Burst capturing...';
  await withPausedStream(async()=>{
    try{
      const j=await (await fetch('/api/burst',{method:'POST'})).json();
      msg.textContent=j.ok?('Burst saved ('+j.count+' frames)'):'Burst failed';
      await loadRoll();await loadStatus();
    }catch{msg.textContent='Burst error';}
  });
  e.target.disabled=false;
};
function pickVideoMime(){
  if(typeof MediaRecorder==='undefined')return null;
  const opts=[
    {mime:'video/mp4',ext:'mp4'},
    {mime:'video/webm;codecs=vp8',ext:'webm'},
    {mime:'video/webm',ext:'webm'}
  ];
  for(const o of opts){
    if(MediaRecorder.isTypeSupported&&MediaRecorder.isTypeSupported(o.mime))return o;
  }
  return {mime:'',ext:'webm'};
}
function fmtElapsed(sec){
  return String(Math.floor(sec/60)).padStart(2,'0')+':'+String(sec%60).padStart(2,'0');
}
document.getElementById('btnRec').onclick=e=>{
  const btn=e.target;
  if(recorder){
    recorder.stop();
    recorder=null;
    if(recTimer){clearInterval(recTimer);recTimer=null;}
    btn.textContent='Record Video';
    btn.classList.remove('rec');
    return;
  }
  const picked=pickVideoMime();
  if(!picked){msg.textContent='Video recording not supported in this browser';return;}
  if(!live.complete||!live.naturalWidth){msg.textContent='Wait for live stream before recording';return;}
  const c=document.createElement('canvas');
  if(!c.captureStream){msg.textContent='Canvas captureStream unsupported in this browser';return;}
  const sideways=(viewRot===90||viewRot===270);
  c.width=sideways?480:640;
  c.height=sideways?640:480;
  const ctx=c.getContext('2d');
  recChunks=[];
  recMime=picked.mime||'video/webm';
  recExt=picked.ext;
  const draw=()=>{
    if(!recorder)return;
    ctx.fillStyle='#07080a';
    ctx.fillRect(0,0,c.width,c.height);
    ctx.save();
    ctx.translate(c.width/2,c.height/2);
    ctx.rotate(viewRot*Math.PI/180);
    ctx.filter=FILTERS[curFilter].css;
    ctx.drawImage(live,-320,-240,640,480);
    ctx.restore();
    ctx.filter='none';
    if(stampOn){
      ctx.font='bold 24px monospace';
      ctx.fillStyle='#ff9d1c';
      ctx.textAlign='right';
      ctx.fillText(document.getElementById('stampTxt').textContent,c.width-18,c.height-18);
    }
    requestAnimationFrame(draw);
  };
  try{
    const stream=c.captureStream(12);
    recorder=picked.mime?new MediaRecorder(stream,{mimeType:picked.mime}):new MediaRecorder(stream);
  }catch(err){
    recorder=null;
    msg.textContent='Could not start recorder: '+(err&&err.message?err.message:'unsupported');
    return;
  }
  recorder.ondataavailable=ev=>{if(ev.data&&ev.data.size)recChunks.push(ev.data);};
  recorder.onstop=()=>{
    const blob=new Blob(recChunks,{type:recMime});
    const a=document.createElement('a');
    a.href=URL.createObjectURL(blob);
    a.download='pocketcam-'+Date.now()+'.'+recExt;
    a.click();
    msg.textContent='Video clip saved (.'+recExt+', '+Math.round(blob.size/1024)+'KB)';
  };
  recorder.start(250);
  recStarted=Date.now();
  btn.textContent='Stop 00:00';
  btn.classList.add('rec');
  recTimer=setInterval(()=>{
    btn.textContent='Stop '+fmtElapsed(Math.floor((Date.now()-recStarted)/1000));
  },500);
  msg.textContent='Recording '+recExt.toUpperCase()+'...';
  draw();
};
document.getElementById('btnRefresh').onclick=()=>{
  withPausedStream(async()=>{await loadRoll();await loadStatus();});
};
async function loadStatus(){
  try{
    const j=await (await fetch('/api/status')).json();
    curFilter=typeof j.filterIdx==='number'?j.filterIdx:curFilter;
    curEv=typeof j.exposureEv==='number'?j.exposureEv:curEv;
    vflip=j.vflip?1:0;
    hmirror=j.hmirror?1:0;
    live.style.filter=FILTERS[curFilter].css;
    renderFilterButtons();
    renderEvButtons();
    document.getElementById('statusTxt').textContent=j.photos+' shots · '+Math.round((j.freeBytes/1024))+'KB free · '+j.batteryPct+'%';
  }catch{document.getElementById('statusTxt').textContent='Offline';}
}
async function loadRoll(){
  try{
    const list=await (await fetch('/api/photos')).json();
    const g=document.getElementById('grid');g.innerHTML='';
    list.reverse().forEach(item=>{
      const d=document.createElement('div');d.className='card';
      d.innerHTML='<div class="card-img"><img src="/api/photo?name='+encodeURIComponent(item.name)+'" loading="lazy"></div><div class="card-foot"><a download="'+item.name+'" href="/api/photo?name='+encodeURIComponent(item.name)+'">Save</a><button data-n="'+item.name+'">Del</button></div>';
      d.querySelector('button').onclick=async()=>{
        await withPausedStream(async()=>{
          await fetch('/api/delete?name='+encodeURIComponent(item.name),{method:'DELETE'});
          await loadRoll();await loadStatus();
        });
      };
      g.appendChild(d);
    });
    applyRotationUI();
  }catch{}
}
renderFilterButtons();
renderEvButtons();
applyRotationUI();
(async()=>{
  await loadStatus();
  await loadRoll();
  startStream();
})();
</script>
</body>
</html>
)rawliteral";
