#ifndef ROVER_WEB_UI_H
#define ROVER_WEB_UI_H

static const char ROVER_MOBILE_HTML[] = R"rawliteral(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Rover Pavimento — Controle Mobile</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:10px;background:#111317;color:#f1f3f5;font-family:system-ui,-apple-system,sans-serif;overscroll-behavior:none}
.wrap{max-width:520px;margin:0 auto;display:flex;flex-direction:column;gap:10px}
header{display:flex;justify-content:space-between;align-items:center;gap:8px}
h1{font-size:1.05rem;margin:0}
.badges{display:flex;gap:6px;flex-wrap:wrap}
.b{padding:4px 9px;border-radius:999px;font-size:.75rem;font-weight:700}
.ok{background:#1b4332;color:#74c69d}
.err{background:#590d22;color:#ff8fa3}
.info{background:#1c2d4a;color:#74c0fc}
.vidbox{position:relative;width:100%;background:#000;border:2px solid #2b3035;border-radius:10px;overflow:hidden;display:flex;align-items:center;justify-content:center;min-height:240px}
#view{display:block;max-width:100%;max-height:46vh;width:auto;height:auto;background:#000}
#rawStream{position:absolute;width:1px;height:1px;opacity:0;pointer-events:none}
.card{background:#1a1d22;border:1px solid #2b3035;border-radius:10px;padding:10px;display:flex;flex-direction:column;gap:8px}
.row{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}
.dpad{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;max-width:290px;margin:2px auto;width:100%;touch-action:none;user-select:none}
.btn{border:none;border-radius:10px;font-weight:700;cursor:pointer;touch-action:none;user-select:none;color:#f8f9fa}
.dir{height:58px;font-size:1.25rem;background:#2b3035;border:1px solid #495057}
.dir.act,.dir:active{background:#1971c2;border-color:#74c0fc;transform:scale(.97)}
.up{grid-column:2;grid-row:1}.left{grid-column:1;grid-row:2}.stop{grid-column:2;grid-row:2;background:#b02a37;font-size:.82rem}.right{grid-column:3;grid-row:2}.down{grid-column:2;grid-row:3}
.slider{width:100%;accent-color:#339af0}
.actbtn{padding:11px 12px;font-size:.9rem;flex:1;min-width:120px}
.primary{background:#1971c2}.primary:active{background:#1864ab}
.rec{background:#2b8a3e}.rec.on{background:#c92a2a}
.dl{background:#5f3dc4}.dl:disabled{background:#2b3035;color:#6c757d}
.sec{background:#2b3035;border:1px solid #495057;padding:7px 10px;font-size:.8rem}
.meta{font-family:monospace;font-size:.8rem;color:#adb5bd}
.msg{font-size:.8rem;color:#74c69d;min-height:1.1em}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <h1>Rover Pavimento</h1>
    <div class="badges">
      <span id="camB" class="b err">Câm ...</span>
      <span id="wsB" class="b err">Motores ...</span>
    </div>
  </header>

  <div class="vidbox">
    <canvas id="view" width="240" height="320"></canvas>
    <img id="rawStream" crossorigin="anonymous" alt="stream">
  </div>

  <div class="row meta">
    <span id="motTxt">L: 0 | R: 0</span>
    <span id="fpsTxt">-- FPS</span>
    <button id="rotBtn" class="btn sec" type="button">Girar: 90°</button>
  </div>

  <div class="card">
    <div class="row" style="font-size:.85rem">
      <span>Velocidade (PWM): <strong id="spdVal">185</strong></span>
      <button id="recamBtn" class="btn sec" type="button">Reconectar Vídeo</button>
    </div>
    <input id="spd" class="slider" type="range" min="80" max="255" value="185">
    <div class="dpad">
      <button class="btn dir up" data-k="w">▲</button>
      <button class="btn dir left" data-k="a">◀</button>
      <button class="btn dir stop" id="estop">PARAR</button>
      <button class="btn dir right" data-k="d">▶</button>
      <button class="btn dir down" data-k="s">▼</button>
    </div>
  </div>

  <div class="card">
    <div class="row" style="font-size:.85rem">
      <strong>Captura de Dataset</strong>
      <span id="cntTxt" class="meta">0 fotos no lote</span>
    </div>
    <div class="row">
      <button id="snapBtn" class="btn actbtn primary" type="button">Tirar Foto (.jpg)</button>
      <button id="batchBtn" class="btn actbtn rec" type="button">Gravar Lote (2/s)</button>
    </div>
    <div class="row">
      <button id="zipBtn" class="btn actbtn dl" type="button" disabled>Baixar ZIP (0)</button>
      <button id="clrBtn" class="btn sec" type="button">Limpar</button>
    </div>
    <div id="msg" class="msg">Conecte no Wi-Fi RoverPavimento e use os botões acima.</div>
  </div>
</div>

<script>
const host = location.hostname || '192.168.4.1';
const rawImg = document.getElementById('rawStream');
const canvas = document.getElementById('view');
const ctx = canvas.getContext('2d');
const camB = document.getElementById('camB');
const wsB = document.getElementById('wsB');
const motTxt = document.getElementById('motTxt');
const fpsTxt = document.getElementById('fpsTxt');
const spd = document.getElementById('spd');
const spdVal = document.getElementById('spdVal');
const rotBtn = document.getElementById('rotBtn');
const cntTxt = document.getElementById('cntTxt');
const zipBtn = document.getElementById('zipBtn');
const batchBtn = document.getElementById('batchBtn');
const msg = document.getElementById('msg');

let rotDeg = 90;
let ws = null;
let keys = {w:false,a:false,s:false,d:false};
let camOk = false;
let batch = []; // [{name, bytes: Uint8Array}]
let batchTimer = null;

function setMsg(t){ msg.textContent = t; }

function startStream(){
  camOk = false;
  camB.textContent = 'Câm ...';
  camB.className = 'b err';
  rawImg.src = `http://${host}:81/stream?t=${Date.now()}`;
}

rawImg.onload = () => {
  camOk = true;
  camB.textContent = 'Câm OK';
  camB.className = 'b ok';
};
rawImg.onerror = () => {
  camOk = false;
  camB.textContent = 'Sem Câm';
  camB.className = 'b err';
};

function drawFrame(){
  if (rawImg.naturalWidth > 0 && rawImg.naturalHeight > 0){
    const sw = rawImg.naturalWidth, sh = rawImg.naturalHeight;
    const swapDim = (rotDeg === 90 || rotDeg === 270);
    const dw = swapDim ? sh : sw, dh = swapDim ? sw : sh;
    if (canvas.width !== dw || canvas.height !== dh){
      canvas.width = dw; canvas.height = dh;
    }
    try {
      ctx.save();
      ctx.translate(dw/2, dh/2);
      ctx.rotate(rotDeg * Math.PI / 180);
      ctx.drawImage(rawImg, -sw/2, -sh/2);
      ctx.restore();
      if (!camOk){ camOk = true; camB.textContent = 'Câm OK'; camB.className = 'b ok'; }
      fpsTxt.textContent = `${dw}x${dh}`;
    } catch {}
  }
  requestAnimationFrame(drawFrame);
}

function connectWs(){
  try {
    ws = new WebSocket(`ws://${host}:82`);
    ws.onopen = () => { wsB.textContent = 'Motores OK'; wsB.className = 'b ok'; };
    ws.onclose = () => { wsB.textContent = 'Motores OFF'; wsB.className = 'b err'; setTimeout(connectWs, 1500); };
    ws.onerror = () => { try{ ws.close(); }catch{} };
  } catch { setTimeout(connectWs, 1500); }
}

function calcMotors(){
  const m = Number(spd.value);
  const thr = (keys.w ? m : 0) - (keys.s ? m : 0);
  const trn = (keys.d ? m : 0) - (keys.a ? m : 0);
  const cl = v => Math.max(-255, Math.min(255, Math.round(v)));
  return {left: cl(thr + trn), right: cl(thr - trn)};
}

function sendMotors(){
  const {left, right} = calcMotors();
  motTxt.textContent = `L: ${left} | R: ${right}`;
  if (ws && ws.readyState === 1){
    ws.send(JSON.stringify({left, right}));
  }
}

function stopAll(){
  keys.w = keys.a = keys.s = keys.d = false;
  document.querySelectorAll('.dir[data-k]').forEach(b => b.classList.remove('act'));
  sendMotors();
}

document.querySelectorAll('.dir[data-k]').forEach(btn => {
  const k = btn.dataset.k;
  const down = e => { e.preventDefault(); keys[k] = true; btn.classList.add('act'); sendMotors(); };
  const up = e => { e.preventDefault(); keys[k] = false; btn.classList.remove('act'); sendMotors(); };
  btn.addEventListener('pointerdown', down);
  btn.addEventListener('pointerup', up);
  btn.addEventListener('pointercancel', up);
  btn.addEventListener('pointerleave', up);
});
document.getElementById('estop').addEventListener('click', stopAll);
window.addEventListener('blur', stopAll);

window.addEventListener('keydown', e => {
  const k = e.key.toLowerCase();
  if (e.code === 'Space'){ e.preventDefault(); stopAll(); return; }
  if (k in keys && !keys[k]){
    keys[k] = true;
    document.querySelector(`.dir[data-k="${k}"]`)?.classList.add('act');
    sendMotors();
  }
});
window.addEventListener('keyup', e => {
  const k = e.key.toLowerCase();
  if (k in keys){
    keys[k] = false;
    document.querySelector(`.dir[data-k="${k}"]`)?.classList.remove('act');
    sendMotors();
  }
});

spd.oninput = () => { spdVal.textContent = spd.value; };
rotBtn.onclick = () => { rotDeg = (rotDeg + 90) % 360; rotBtn.textContent = `Girar: ${rotDeg}°`; };
document.getElementById('recamBtn').onclick = startStream;

function tsName(){
  const d = new Date(), p = (n,l=2) => String(n).padStart(l,'0');
  return `${d.getFullYear()}${p(d.getMonth()+1)}${p(d.getDate())}_${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}_${p(d.getMilliseconds(),3)}`;
}

function captureBlob(cb){
  if (!camOk){ setMsg('Aguardando vídeo da câmera...'); return; }
  canvas.toBlob(blob => { if (blob) cb(blob); }, 'image/jpeg', 0.95);
}

function triggerDownload(blob, filename){
  const u = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = u; a.download = filename;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(u), 3000);
}

document.getElementById('snapBtn').onclick = () => {
  captureBlob(blob => {
    const fn = `rover_${tsName()}.jpg`;
    triggerDownload(blob, fn);
    setMsg(`Foto salva: ${fn}`);
  });
};

function updateBatchUi(){
  cntTxt.textContent = `${batch.length} ${batch.length===1?'foto':'fotos'} no lote`;
  zipBtn.textContent = `Baixar ZIP (${batch.length})`;
  zipBtn.disabled = batch.length === 0;
}

function addBatchFrame(){
  if (!camOk) return;
  if (batch.length >= 250){ toggleBatch(); setMsg('Limite de 250 fotos no lote atingido. Baixe o ZIP!'); return; }
  captureBlob(async blob => {
    const buf = new Uint8Array(await blob.arrayBuffer());
    const fn = `frame_${tsName()}.jpg`;
    batch.push({name: fn, bytes: buf});
    updateBatchUi();
    setMsg(`Gravando lote: ${fn}`);
  });
}

function toggleBatch(){
  if (batchTimer){
    clearInterval(batchTimer); batchTimer = null;
    batchBtn.textContent = 'Gravar Lote (2/s)';
    batchBtn.classList.remove('on');
    setMsg(`Lote pausado com ${batch.length} fotos. Toque em Baixar ZIP.`);
  } else {
    addBatchFrame();
    batchTimer = setInterval(addBatchFrame, 500);
    batchBtn.textContent = 'Parar Lote';
    batchBtn.classList.add('on');
  }
}
batchBtn.onclick = toggleBatch;

document.getElementById('clrBtn').onclick = () => {
  if (batchTimer) toggleBatch();
  batch = []; updateBatchUi(); setMsg('Lote limpo.');
};

// Monta arquivo ZIP (STORE, sem recomprimir JPEGs) 100% no navegador do celular
const crcTbl = (() => {
  const t = new Uint32Array(256);
  for (let i = 0; i < 256; i++){
    let c = i;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
    t[i] = c >>> 0;
  }
  return t;
})();
function crc32(b){
  let c = 0xFFFFFFFF;
  for (let i = 0; i < b.length; i++) c = crcTbl[(c ^ b[i]) & 0xFF] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}
function buildZip(files){
  const parts = [], central = [];
  let offset = 0;
  const enc = new TextEncoder();
  for (const f of files){
    const nameB = enc.encode(f.name);
    const data = f.bytes;
    const crc = crc32(data);
    const lh = new ArrayBuffer(30);
    const lv = new DataView(lh);
    lv.setUint32(0, 0x04034b50, true); lv.setUint16(4, 20, true);
    lv.setUint32(14, crc, true); lv.setUint32(18, data.length, true);
    lv.setUint32(22, data.length, true); lv.setUint16(26, nameB.length, true);
    parts.push(new Uint8Array(lh), nameB, data);

    const ch = new ArrayBuffer(46);
    const cv = new DataView(ch);
    cv.setUint32(0, 0x02014b50, true); cv.setUint16(4, 20, true); cv.setUint16(6, 20, true);
    cv.setUint32(16, crc, true); cv.setUint32(20, data.length, true);
    cv.setUint32(24, data.length, true); cv.setUint16(28, nameB.length, true);
    cv.setUint32(42, offset, true);
    central.push(new Uint8Array(ch), nameB);
    offset += 30 + nameB.length + data.length;
  }
  let cSize = 0;
  for (const c of central) cSize += c.length;
  const eocd = new ArrayBuffer(22);
  const ev = new DataView(eocd);
  ev.setUint32(0, 0x06054b50, true);
  ev.setUint16(8, files.length, true); ev.setUint16(10, files.length, true);
  ev.setUint32(12, cSize, true); ev.setUint32(16, offset, true);
  return new Blob([...parts, ...central, new Uint8Array(eocd)], {type:'application/zip'});
}

zipBtn.onclick = () => {
  if (!batch.length) return;
  const zipBlob = buildZip(batch);
  const fn = `rover_dataset_${tsName()}.zip`;
  triggerDownload(zipBlob, fn);
  setMsg(`ZIP baixado (${batch.length} fotos): ${fn}`);
};

startStream();
connectWs();
requestAnimationFrame(drawFrame);
setInterval(sendMotors, 150);
</script>
</body>
</html>
)rawliteral";

#endif // ROVER_WEB_UI_H
