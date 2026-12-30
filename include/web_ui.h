#pragma once
#include <pgmspace.h>

// Playful Y2K pocket digicam UI served directly by the ESP32-S3 at http://192.168.4.1
static const char POCKETCAM_INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>PocketCam S3</title>
<style>
  *{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
  body{background:#121318;background-image:radial-gradient(circle at 20% 0%,#231d33 0%,transparent 48%),radial-gradient(circle at 85% 100%,#2b1d12 0%,transparent 45%);color:#fff7eb;font-family:"Trebuchet MS",system-ui,-apple-system,sans-serif;padding:14px;min-height:100vh}
  .shell{max-width:480px;margin:0 auto}
  header{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px;gap:10px}
  .brand h1{font-size:21px;letter-spacing:-0.02em;color:#ffbe55;text-shadow:0 2px 0 #4a2900;line-height:1.1}
  .brand small{display:block;font-size:11px;color:#a5b4fc;font-weight:700;letter-spacing:0.06em;text-transform:uppercase;margin-top:2px}
  .stats{background:#1e202b;border:2px solid #35394d;border-radius:14px;padding:6px 10px;font-family:ui-monospace,monospace;font-size:11px;color:#d6dcff;text-align:right;box-shadow:0 3px 0 #0b0c10}
  .body-cam{background:#1e202b;border:2px solid #35394d;border-radius:22px;padding:12px;box-shadow:0 8px 0 #0c0d12,0 18px 34px rgba(0,0,0,.45)}
  .vf{position:relative;width:100%;aspect-ratio:4/3;background:#07080c;border:3px solid #0d0e14;border-radius:16px;overflow:hidden;display:flex;align-items:center;justify-content:center;box-shadow:inset 0 0 24px rgba(0,0,0,.6)}
  .vf.portrait{aspect-ratio:3/4;max-width:300px;margin:0 auto}
  .vf img{max-width:100%;max-height:100%;width:100%;height:100%;object-fit:contain;display:block;transition:transform .18s ease}
  .vf-idle{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;background:rgba(10,11,16,.72);padding:16px;text-align:center}
  .vf-idle.hidden{display:none}
  .vf-idle p{font-size:12px;color:#d6dcff;font-weight:700;max-width:240px;line-height:1.35}
  .flash{position:absolute;inset:0;background:#fff;opacity:0;pointer-events:none;transition:opacity .18s ease}
  .flash.on{opacity:.9;transition:none}
  .corner{position:absolute;width:18px;height:18px;border:3px solid rgba(255,190,85,.8);pointer-events:none}
  .c-tl{top:9px;left:9px;border-right:0;border-bottom:0;border-radius:4px 0 0 0}
  .c-tr{top:9px;right:9px;border-left:0;border-bottom:0;border-radius:0 4px 0 0}
  .c-bl{bottom:9px;left:9px;border-right:0;border-top:0;border-radius:0 0 0 4px}
  .c-br{bottom:9px;right:9px;border-left:0;border-top:0;border-radius:0 0 4px 0}
  .rec-badge{position:absolute;top:11px;left:14px;display:none;align-items:center;gap:6px;background:rgba(15,16,20,.82);border:1.5px solid #ff5c5c;border-radius:99px;padding:3px 9px;font-family:ui-monospace,monospace;font-size:11px;font-weight:800;color:#ff8080}
  .rec-badge.on{display:flex}
  .rec-dot{width:8px;height:8px;border-radius:50%;background:#ff4d4d;animation:blink .9s infinite}
  @keyframes blink{0%,49%{opacity:1}50%,100%{opacity:.25}}
  .stamp{position:absolute;right:14px;bottom:11px;font-family:ui-monospace,monospace;font-weight:800;font-size:15px;color:#ff9d1c;text-shadow:0 0 8px rgba(255,100,0,.9),1px 1px 0 #000;pointer-events:none}
  .row{display:flex;gap:8px;margin-top:11px;flex-wrap:wrap;align-items:center;justify-content:center}
  .row.left{justify-content:flex-start}
  .lbl{font-size:11px;font-weight:800;color:#a5b4fc;text-transform:uppercase;letter-spacing:.05em;min-width:44px}
  button{background:#292c3b;color:#fff7eb;border:2px solid #3f445c;border-radius:14px;padding:9px 13px;font-size:13px;font-weight:800;cursor:pointer;box-shadow:0 3px 0 #11131a;transition:transform .08s,box-shadow .08s,background .12s;font-family:inherit}
  button:active{transform:translateY(2px);box-shadow:0 1px 0 #11131a}
  button.sm{padding:6px 10px;font-size:11.5px;border-radius:11px}
  button.snap{background:linear-gradient(180deg,#ffca57 0%,#ff981a 100%);color:#1b1200;border-color:#ffd982;flex:1.4;font-size:15px;padding:12px 14px;border-radius:16px;box-shadow:0 4px 0 #995300}
  button.snap:active{box-shadow:0 1px 0 #995300}
  button.burst{background:#3a2f59;border-color:#7d68c7;color:#ede9fe;padding:12px 13px;border-radius:16px;box-shadow:0 4px 0 #1e1733}
  button.burst:active{box-shadow:0 1px 0 #1e1733}
  button.recbtn{background:#2d2226;border-color:#ff6b6b;color:#ffd4d4;padding:12px 13px;border-radius:16px;box-shadow:0 4px 0 #4d191e}
  button.recbtn.rec{background:#ff4d4d;border-color:#ffaaaa;color:#fff;box-shadow:0 4px 0 #8a1616}
  #filters{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;width:100%}
  button.chip{padding:8px 4px;font-size:11.5px;border-radius:12px}
  button.chip.active{background:#ffbe55;color:#1b1200;border-color:#ffe3a3;box-shadow:0 3px 0 #995300}
  button.ev.active{background:#6ee7b7;color:#052e16;border-color:#a7f3d0;box-shadow:0 3px 0 #065f46}
  button.tool.on{background:#313652;border-color:#a5b4fc;color:#e0e7ff}
  button:disabled{opacity:.55;cursor:wait}
  .msg{background:#14151e;border:1.5px dashed #35394d;border-radius:12px;padding:7px 10px;font-family:ui-monospace,monospace;font-size:12px;color:#ffd175;margin-top:11px;min-height:32px;display:flex;align-items:center;justify-content:center;text-align:center}
  .roll-head{display:flex;justify-content:space-between;align-items:center;margin:20px 2px 10px}
  h2{font-size:16px;color:#ffbe55;letter-spacing:-0.01em}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(135px,1fr));gap:10px}
  .empty{grid-column:1/-1;background:#1e202b;border:2px dashed #35394d;border-radius:16px;padding:24px 12px;text-align:center;color:#a5b4fc;font-size:13px;font-weight:700}
  .card{background:#fefbf4;color:#1f232c;border-radius:12px;padding:6px 6px 8px;box-shadow:0 4px 0 #0b0c10;transform:rotate(0deg);transition:transform .12s}
  .card:nth-child(odd){transform:rotate(-0.8deg)}
  .card:nth-child(even){transform:rotate(0.8deg)}
  .card:hover{transform:rotate(0deg) scale(1.02)}
  .card-img{background:#101218;border-radius:8px;aspect-ratio:4/3;display:flex;align-items:center;justify-content:center;overflow:hidden}
  .card-img.portrait{aspect-ratio:3/4}
  .card-img img{width:100%;height:100%;object-fit:contain;display:block}
  .card-foot{display:flex;justify-content:space-between;align-items:center;padding:6px 3px 0;font-family:ui-monospace,monospace;font-size:11px;font-weight:700}
  .card-foot span{color:#52525b;font-size:10px;overflow:hidden;text-overflow:ellipsis;max-width:64px}
  .card-foot a,.card-foot button{background:none;border:none;box-shadow:none;padding:2px 5px;font-size:11px;font-weight:800;text-decoration:none;border-radius:6px}
  .card-foot a{color:#b45309}
  .card-foot button{color:#dc2626}
  .hint{text-align:center;font-size:11px;color:#8e94ad;margin-top:14px;font-family:ui-monospace,monospace}
</style>
</head>
<body>
<div class="shell">
  <header>
    <div class="brand">
      <h1>PocketCam S3</h1>
      <small>Y2K Toy Cam</small>
    </div>
    <div class="stats" id="statusTxt">Waking up...</div>
  </header>

  <div class="body-cam">
    <div class="vf" id="vfBox">
      <img id="live" alt="Live view" crossorigin="anonymous">
      <div class="vf-idle" id="vfIdle">
        <button class="sm tool on" id="btnStartOverlay" style="padding:10px 18px;font-size:13px">Start Live View</button>
        <p>Paused so buttons, snaps &amp; roll stay instant!</p>
      </div>
      <div class="corner c-tl"></div>
      <div class="corner c-tr"></div>
      <div class="corner c-bl"></div>
      <div class="corner c-br"></div>
      <div class="rec-badge" id="recBadge"><span class="rec-dot"></span><span id="recTxt">REC 00:00</span></div>
      <div class="stamp" id="stampTxt"></div>
      <div class="flash" id="flash"></div>
    </div>

    <div class="row">
      <button class="snap" id="btnSnap">SNAP!</button>
      <button class="recbtn" id="btnRec">REC</button>
    </div>

    <div class="row" id="filters"></div>

    <div class="row left">
      <span class="lbl">Light</span>
      <div id="evBox" style="display:flex;gap:6px;flex:1"></div>
    </div>

    <div class="row">
      <button class="sm tool" id="btnLiveToggle">Start Live</button>
      <button class="sm tool" id="btnRot">Rot: 0°</button>
      <button class="sm tool" id="btnFlip">Flip 180°</button>
      <button class="sm tool on" id="btnStamp">Stamp: ON</button>
    </div>

    <div class="msg" id="msg">Ready! Press SNAP! or Start Live</div>
  </div>

  <div class="roll-head">
    <h2>Photo Roll</h2>
    <button class="sm" id="btnRefresh">Refresh</button>
  </div>
  <div class="grid" id="grid"></div>
  <div class="hint">Hardware: PWR = Snap &middot; BOOT = Filter / Wi-Fi</div>
</div>
<script>
const FILTERS=[
  {id:0,name:'CCD',vibe:'Cool 2002 snap',css:'contrast(1.2) saturate(0.88) hue-rotate(-14deg) brightness(1.02)'},
  {id:1,name:'VIVID',vibe:'Toy disposable pop',css:'contrast(1.28) saturate(1.8) brightness(1.07)'},
  {id:2,name:'VHS',vibe:'94 warm tape',css:'contrast(0.94) sepia(0.62) saturate(0.82) brightness(1.06)'},
  {id:3,name:'B&W',vibe:'Ilford zine mono',css:'grayscale(1) contrast(1.62)'},
  {id:4,name:'NIGHT',vibe:'Camcorder IR green',css:'grayscale(1) sepia(1) hue-rotate(72deg) saturate(4) contrast(1.5)'},
  {id:5,name:'GOLD',vibe:'Gold 200 35mm film',css:'contrast(1.16) saturate(1.42) sepia(0.42) brightness(1.06)'},
  {id:6,name:'POLA',vibe:'Instant 79 faded',css:'contrast(0.78) saturate(0.72) sepia(0.36) brightness(1.16)'},
  {id:7,name:'NEG',vibe:'Analog film strip',css:'invert(1) contrast(1.24) saturate(1.05)'}
];
let curFilter=0,curEv=1,vflip=1,hmirror=1,stampOn=true,viewRot=0,streamOn=false,latestPhotoUrl='';
let liveAbort=null,liveLoopId=0,liveObjUrl=null;
let recorder=null,recChunks=[],recTimer=null,recStarted=0,recMime='video/webm',recExt='webm',busy=false;
try{
  const saved=localStorage.getItem('pcam_rot_v3');
  if(saved!==null){const p=parseInt(saved,10);if([0,90,180,270].includes(p))viewRot=p;}
}catch{}
const live=document.getElementById('live'),vfBox=document.getElementById('vfBox'),vfIdle=document.getElementById('vfIdle'),msg=document.getElementById('msg');
const flash=document.getElementById('flash'),recBadge=document.getElementById('recBadge'),recTxt=document.getElementById('recTxt'),liveBtn=document.getElementById('btnLiveToggle');

function sleep(ms){return new Promise(r=>setTimeout(r,ms));}
function triggerFlash(){
  flash.classList.add('on');
  setTimeout(()=>flash.classList.remove('on'),140);
}
function updateStreamUI(){
  liveBtn.textContent=streamOn?'Stop Live':'Start Live';
  liveBtn.classList.toggle('on',streamOn);
  vfIdle.classList.toggle('hidden',streamOn);
  tickStamp();
}
function revokeLiveObj(){
  if(liveObjUrl){URL.revokeObjectURL(liveObjUrl);liveObjUrl=null;}
}
async function pollLiveLoop(myId){
  while(streamOn&&myId===liveLoopId&&!busy){
    try{
      liveAbort=new AbortController();
      const r=await fetch('/api/preview?t='+Date.now(),{signal:liveAbort.signal,cache:'no-store'});
      if(!r.ok)break;
      const blob=await r.blob();
      if(!streamOn||myId!==liveLoopId)break;
      const nextUrl=URL.createObjectURL(blob);
      const oldUrl=liveObjUrl;
      liveObjUrl=nextUrl;
      live.src=nextUrl;
      if(oldUrl)URL.revokeObjectURL(oldUrl);
    }catch(err){
      if(err&&err.name==='AbortError')break;
      await sleep(300);
    }
    await sleep(180);
  }
}
async function setStreamActive(on){
  if(!on&&recorder){msg.textContent='Tap STOP recording first!';return;}
  if(on===streamOn)return;
  streamOn=on;
  liveLoopId++;
  const myId=liveLoopId;
  if(liveAbort){liveAbort.abort();liveAbort=null;}
  if(on){
    updateStreamUI();
    msg.textContent='Starting 240p live view...';
    await fetch('/api/live?on=1').catch(()=>{});
    if(streamOn&&myId===liveLoopId){
      msg.textContent='Live 240p view active!';
      pollLiveLoop(myId);
    }
  }else{
    revokeLiveObj();
    if(latestPhotoUrl){live.src=latestPhotoUrl;}else{live.removeAttribute('src');}
    updateStreamUI();
    await fetch('/api/live?on=0').catch(()=>{});
    msg.textContent='Live view stopped — camera ready!';
  }
}
async function withPausedStream(fn){
  if(recorder){msg.textContent='Tap STOP before changing settings!';return;}
  if(!streamOn){return await fn();}
  busy=true;
  if(liveAbort){liveAbort.abort();liveAbort=null;}
  liveLoopId++;
  const myId=liveLoopId;
  await sleep(60);
  try{return await fn();}
  finally{
    busy=false;
    if(streamOn){
      await fetch('/api/live?on=1').catch(()=>{});
      if(streamOn&&myId===liveLoopId)pollLiveLoop(myId);
    }
  }
}
document.addEventListener('visibilitychange',()=>{
  if(document.hidden&&streamOn&&!recorder){setStreamActive(false);}
});
function applyRotationUI(){
  const sideways=(viewRot===90||viewRot===270);
  vfBox.classList.toggle('portrait',sideways);
  live.style.transform='rotate('+viewRot+'deg)'+(sideways?' scale(0.75)':'');
  const rotBtn=document.getElementById('btnRot');
  rotBtn.textContent='Rot: '+viewRot+'°';
  rotBtn.classList.toggle('on',viewRot!==0);
  document.querySelectorAll('.card-img').forEach(el=>{
    el.classList.toggle('portrait',sideways);
    const img=el.querySelector('img');
    if(img)img.style.transform='rotate('+viewRot+'deg)'+(sideways?' scale(0.75)':'');
  });
}
function tickStamp(){
  const d=new Date();
  const s="'"+String(d.getFullYear()).slice(-2)+" "+String(d.getMonth()+1).padStart(2,'0')+" "+String(d.getDate()).padStart(2,'0');
  // Overlay live date only during Live View (saved stills have the real stamp burned into the JPEG!)
  document.getElementById('stampTxt').textContent=(stampOn&&streamOn)?s:'';
}
tickStamp();setInterval(tickStamp,1000);

function renderFilterButtons(){
  const fbox=document.getElementById('filters');fbox.innerHTML='';
  FILTERS.forEach(f=>{
    const b=document.createElement('button');
    b.className='chip'+(f.id===curFilter?' active':'');
    b.textContent=f.name;
    b.onclick=()=>setFilter(f.id);
    fbox.appendChild(b);
  });
}
function renderEvButtons(){
  const ebox=document.getElementById('evBox');ebox.innerHTML='';
  [-2,-1,0,1,2].forEach(ev=>{
    const b=document.createElement('button');
    b.className='sm ev'+(ev===curEv?' active':'');
    b.style.flex='1';
    b.textContent=ev>0?('+'+ev):String(ev);
    b.onclick=()=>setEv(ev);
    ebox.appendChild(b);
  });
}
async function setFilter(idx,sync){
  curFilter=idx;
  // Saved stills already carry hardware/software filter; only preview filter during Live View
  live.style.filter=streamOn?FILTERS[idx].css:'none';
  renderFilterButtons();
  if(sync!==false){
    await withPausedStream(async()=>{
      await fetch('/api/filter?id='+idx).catch(()=>{});
      msg.textContent=FILTERS[idx].name+' mode: '+FILTERS[idx].vibe+'!';
    });
  }
}
async function setEv(ev){
  curEv=ev;
  renderEvButtons();
  await withPausedStream(async()=>{
    await fetch('/api/exposure?ev='+ev).catch(()=>{});
    msg.textContent=(ev>0?'Brighter! ':'')+(ev<0?'Moodier! ':'')+'Light EV '+(ev>0?'+'+ev:ev);
  });
}
liveBtn.onclick=()=>setStreamActive(!streamOn);
document.getElementById('btnStartOverlay').onclick=()=>setStreamActive(true);
document.getElementById('btnRot').onclick=()=>{
  viewRot=(viewRot+90)%360;
  try{localStorage.setItem('pcam_rot_v3',String(viewRot));}catch{}
  applyRotationUI();
  msg.textContent='Turned view to '+viewRot+'°!';
};
document.getElementById('btnFlip').onclick=async()=>{
  vflip=vflip?0:1;
  hmirror=hmirror?0:1;
  await withPausedStream(async()=>{
    await fetch('/api/orient?vflip='+vflip+'&hmirror='+hmirror).catch(()=>{});
    msg.textContent='Sensor flipped 180°!';
  });
};
document.getElementById('btnStamp').onclick=async e=>{
  stampOn=!stampOn;
  e.target.textContent='Stamp: '+(stampOn?'ON':'OFF');
  e.target.classList.toggle('on',stampOn);
  tickStamp();
  await withPausedStream(async()=>{
    await fetch('/api/stamp?on='+(stampOn?1:0)).catch(()=>{});
    msg.textContent=stampOn?'Date stamp ON (burned into shots!)':'Date stamp OFF';
  });
};
document.getElementById('btnSnap').onclick=async e=>{
  e.target.disabled=true;
  triggerFlash();
  msg.textContent='Click! Saving photo...';
  await withPausedStream(async()=>{
    try{
      const j=await (await fetch('/api/capture',{method:'POST'})).json();
      msg.textContent=j.ok?('Nice! Saved '+j.name+(j.w?' ('+j.w+'×'+j.h+')':'')):'Oops! Try snapping again';
      await loadRoll();await loadStatus();
    }catch{msg.textContent='Oops! Camera busy, try again';}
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
    recBadge.classList.remove('on');
    btn.textContent='REC';
    btn.classList.remove('rec');
    return;
  }
  if(!streamOn){msg.textContent='Tap Start Live first to record video!';return;}
  const picked=pickVideoMime();
  if(!picked){msg.textContent='Video not supported on this browser :(';return;}
  if(!live.complete||!live.naturalWidth){msg.textContent='Wait for live view to appear first!';return;}
  const c=document.createElement('canvas');
  if(!c.captureStream){msg.textContent='Video recording unsupported here :(';return;}
  const sideways=(viewRot===90||viewRot===270);
  c.width=sideways?240:320;
  c.height=sideways?320:240;
  const ctx=c.getContext('2d');
  recChunks=[];
  recMime=picked.mime||'video/webm';
  recExt=picked.ext;
  const draw=()=>{
    if(!recorder)return;
    ctx.fillStyle='#07080c';
    ctx.fillRect(0,0,c.width,c.height);
    ctx.save();
    ctx.translate(c.width/2,c.height/2);
    ctx.rotate(viewRot*Math.PI/180);
    ctx.filter=FILTERS[curFilter].css;
    ctx.drawImage(live,-160,-120,320,240);
    ctx.restore();
    ctx.filter='none';
    if(stampOn){
      ctx.font='bold 14px monospace';
      ctx.fillStyle='#ff9d1c';
      ctx.textAlign='right';
      const d=new Date();
      const s="'"+String(d.getFullYear()).slice(-2)+" "+String(d.getMonth()+1).padStart(2,'0')+" "+String(d.getDate()).padStart(2,'0');
      ctx.fillText(s,c.width-10,c.height-10);
    }
    requestAnimationFrame(draw);
  };
  try{
    const stream=c.captureStream(10);
    recorder=picked.mime?new MediaRecorder(stream,{mimeType:picked.mime}):new MediaRecorder(stream);
  }catch(err){
    recorder=null;
    msg.textContent='Recorder hiccup: '+(err&&err.message?err.message:'try Chrome/Safari');
    return;
  }
  recorder.ondataavailable=ev=>{if(ev.data&&ev.data.size)recChunks.push(ev.data);};
  recorder.onstop=()=>{
    const blob=new Blob(recChunks,{type:recMime});
    const a=document.createElement('a');
    a.href=URL.createObjectURL(blob);
    a.download='pocketcam-'+Date.now()+'.'+recExt;
    a.click();
    msg.textContent='Roll saved! (.'+recExt+', '+Math.round(blob.size/1024)+'KB)';
  };
  recorder.start(250);
  recStarted=Date.now();
  btn.textContent='STOP';
  btn.classList.add('rec');
  recTxt.textContent='REC 00:00';
  recBadge.classList.add('on');
  recTimer=setInterval(()=>{
    recTxt.textContent='REC '+fmtElapsed(Math.floor((Date.now()-recStarted)/1000));
  },500);
  msg.textContent='Action! Recording 240p '+recExt.toUpperCase()+'...';
  draw();
};
document.getElementById('btnRefresh').onclick=()=>{
  withPausedStream(async()=>{await loadRoll();await loadStatus();msg.textContent='Roll refreshed!';});
};
async function syncTime(){
  const d=new Date();
  const q='y='+d.getFullYear()+'&m='+(d.getMonth()+1)+'&d='+d.getDate()+'&h='+d.getHours()+'&min='+d.getMinutes()+'&s='+d.getSeconds();
  await fetch('/api/time?'+q).catch(()=>{});
}
async function loadStatus(){
  try{
    const j=await (await fetch('/api/status')).json();
    curFilter=typeof j.filterIdx==='number'?j.filterIdx:curFilter;
    curEv=typeof j.exposureEv==='number'?j.exposureEv:curEv;
    vflip=j.vflip?1:0;
    hmirror=j.hmirror?1:0;
    stampOn=j.dateStamp!==false;
    const sb=document.getElementById('btnStamp');
    sb.textContent='Stamp: '+(stampOn?'ON':'OFF');
    sb.classList.toggle('on',stampOn);
    live.style.filter=streamOn?FILTERS[curFilter].css:'none';
    renderFilterButtons();
    renderEvButtons();
    tickStamp();
    const pwr=(typeof j.batteryPct==='number'&&j.batteryPct>=0&&j.batteryPct<=100)?(j.batteryPct+'%'):'USB';
    document.getElementById('statusTxt').textContent=j.photos+' pics · '+pwr;
  }catch{document.getElementById('statusTxt').textContent='Offline';}
}
async function loadRoll(){
  try{
    const list=await (await fetch('/api/photos')).json();
    const g=document.getElementById('grid');g.innerHTML='';
    if(!list.length){
      latestPhotoUrl='';
      g.innerHTML='<div class="empty">No pics yet! Hit SNAP! to take your first shot.</div>';
      return;
    }
    const newest=list.slice().reverse();
    latestPhotoUrl='/api/photo?name='+encodeURIComponent(newest[0].name);
    if(!streamOn){live.src=latestPhotoUrl;live.style.filter='none';}
    newest.forEach(item=>{
      const d=document.createElement('div');d.className='card';
      const label=item.name.replace('.jpg','');
      d.innerHTML='<div class="card-img"><img src="/api/photo?name='+encodeURIComponent(item.name)+'" loading="lazy"></div><div class="card-foot"><span>'+label+'</span><div><a download="'+item.name+'" href="/api/photo?name='+encodeURIComponent(item.name)+'">Save</a><button data-n="'+item.name+'">Del</button></div></div>';
      d.querySelector('button').onclick=async()=>{
        await withPausedStream(async()=>{
          await fetch('/api/delete?name='+encodeURIComponent(item.name),{method:'DELETE'});
          await loadRoll();await loadStatus();
          msg.textContent='Poof! Deleted '+label;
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
updateStreamUI();
(async()=>{
  await syncTime();
  await loadStatus();
  await loadRoll();
})();
</script>
</body>
</html>
)rawliteral";
