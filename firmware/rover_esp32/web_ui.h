#ifndef ROVER_WEB_UI_H
#define ROVER_WEB_UI_H

static const char ROVER_MOBILE_HTML[] = R"rawliteral(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Rover Pavimento — TinyML ESP32-S3</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:10px;background:#111317;color:#f1f3f5;font-family:system-ui,-apple-system,sans-serif;overscroll-behavior:none}
.wrap{max-width:520px;margin:0 auto;display:flex;flex-direction:column;gap:10px}
header{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}
h1{font-size:1.05rem;margin:0}
.badges{display:flex;gap:6px;flex-wrap:wrap}
.b{padding:4px 9px;border-radius:999px;font-size:.75rem;font-weight:700}
.ok{background:#1b4332;color:#74c69d}
.err{background:#590d22;color:#ff8fa3}
.warn{background:#5c2b00;color:#ffc078}
.info{background:#1c2d4a;color:#74c0fc}
.vidbox{position:relative;width:100%;background:#000;border:3px solid #2b3035;border-radius:10px;overflow:hidden;display:flex;align-items:center;justify-content:center;min-height:240px;transition:border-color .2s,box-shadow .2s}
.vidbox.fault{border-color:#ff4d6d;box-shadow:0 0 18px rgba(255,77,109,.55)}
.vidbox.clean{border-color:#2b8a3e}
.stage{position:relative;overflow:hidden;width:240px;height:320px;max-width:100%}
#view{position:absolute;left:50%;top:50%;width:320px;height:240px;transform:translate(-50%,-50%) rotate(90deg);background:#000;will-change:transform}
.hud{position:absolute;top:8px;left:8px;right:8px;display:flex;justify-content:space-between;align-items:center;gap:6px;pointer-events:none}
.pill{padding:5px 10px;border-radius:8px;font-size:.82rem;font-weight:800;letter-spacing:.02em;background:rgba(17,19,23,.85);border:1px solid rgba(255,255,255,.15)}
.pill.fault{background:rgba(201,42,42,.92);color:#fff;border-color:#ff8787}
.pill.clean{background:rgba(43,138,62,.88);color:#fff;border-color:#8ce99a}
.pill.wait{background:rgba(33,37,41,.85);color:#ced4da}
.card{background:#1a1d22;border:1px solid #2b3035;border-radius:10px;padding:10px;display:flex;flex-direction:column;gap:8px}
.aicard{border-width:2px;transition:border-color .2s,background .2s}
.aicard.fault{border-color:#ff4d6d;background:#261318}
.aicard.clean{border-color:#2b8a3e;background:#132118}
.ai-title{font-size:1.05rem;font-weight:800;letter-spacing:.02em}
.ai-title.fault{color:#ff8fa3}
.ai-title.clean{color:#74c69d}
.barwrap{position:relative;height:14px;background:#2b3035;border-radius:999px;overflow:hidden}
.barfill{height:100%;width:0%;background:#2b8a3e;transition:width .18s,background .18s}
.barfill.fault{background:#e03131}
.barthr{position:absolute;top:0;bottom:0;width:2px;background:#ffd43b;left:50%}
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
.sec.on{background:#1971c2;border-color:#74c0fc}
.meta{font-family:monospace;font-size:.8rem;color:#adb5bd}
.msg{font-size:.8rem;color:#74c69d;min-height:1.1em}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <h1>Rover Pavimento <span class="meta">TinyML</span></h1>
    <div class="badges">
      <span id="aiB" class="b warn">IA ...</span>
      <span id="camB" class="b err">Câm ...</span>
      <span id="wsB" class="b err">WS ...</span>
    </div>
  </header>

  <div id="vidBox" class="vidbox">
    <div id="stage" class="stage"><img id="view" crossorigin="anonymous" alt="stream" decoding="async"></div>
    <div class="hud">
      <span id="hudState" class="pill wait">AGUARDANDO IA...</span>
      <span id="hudMs" class="pill wait">-- ms</span>
    </div>
  </div>

  <div id="aiCard" class="card aicard">
    <div class="row">
      <span id="aiTitle" class="ai-title">Aguardando inferência na ESP32-S3...</span>
      <strong id="aiProbTxt" class="meta">--%</strong>
    </div>
    <div class="barwrap">
      <div id="aiBar" class="barfill"></div>
      <div id="aiThrMark" class="barthr" style="left:25%"></div>
    </div>
    <div class="row meta">
      <span id="aiModelTxt">Modelo: --</span>
      <span id="aiEventsTxt">Alertas: 0</span>
    </div>
    <div class="row" style="font-size:.82rem">
      <span>Limiar de falha: <strong id="thrVal">25%</strong></span>
      <button id="beepBtn" class="btn sec" type="button">Som Alerta: OFF</button>
    </div>
    <input id="thr" class="slider" type="range" min="15" max="85" value="25">
  </div>

  <div class="row meta">
    <span id="motTxt">L: 0 | R: 0</span>
    <span id="fpsTxt">--</span>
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
    <div id="msg" class="msg">Inferência 100% embarcada na ESP32-S3 (sem backend no notebook).</div>
  </div>
</div>

<script>
const host = location.hostname || '192.168.4.1';
const rawImg = document.getElementById('view');
const stage = document.getElementById('stage');
const snapCanvas = document.createElement('canvas');
const snapCtx = snapCanvas.getContext('2d');
const vidBox = document.getElementById('vidBox');
const hudState = document.getElementById('hudState');
const hudMs = document.getElementById('hudMs');
const aiB = document.getElementById('aiB');
const aiCard = document.getElementById('aiCard');
const aiTitle = document.getElementById('aiTitle');
const aiProbTxt = document.getElementById('aiProbTxt');
const aiBar = document.getElementById('aiBar');
const aiThrMark = document.getElementById('aiThrMark');
const aiModelTxt = document.getElementById('aiModelTxt');
const aiEventsTxt = document.getElementById('aiEventsTxt');
const thr = document.getElementById('thr');
const thrVal = document.getElementById('thrVal');
const beepBtn = document.getElementById('beepBtn');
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
let batch = [];
let batchTimer = null;
let beepOn = false;
let lastFault = false;
let audioCtx = null;
let lastNatW = 0, lastNatH = 0;
let streamStartMs = 0;
let lastCamFrames = -1, lastCamFramesMs = 0;

function setMsg(t){ msg.textContent = t; }
// Só toca no DOM quando o valor muda (evita recálculo de estilo/layout a cada telemetria)
function setText(el, t){ if (el.textContent !== t) el.textContent = t; }
function setCls(el, c){ if (el.className !== c) el.className = c; }

function playBeep(){
  if (!beepOn) return;
  try {
    if (!audioCtx) audioCtx = new (window.AudioContext || window.webkitAudioContext)();
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    osc.type = 'triangle';
    osc.frequency.value = 880;
    gain.gain.value = 0.12;
    osc.connect(gain); gain.connect(audioCtx.destination);
    osc.start();
    osc.stop(audioCtx.currentTime + 0.14);
  } catch {}
}

function updateAiUi(d){
  if (!d || d.type !== 'telemetry') return;
  if (!d.ai_ready){
    setText(aiB, d.ai_enabled ? 'IA Init...' : 'IA OFF');
    setCls(aiB, 'b warn');
    setText(hudState, d.ai_enabled ? 'INICIALIZANDO IA...' : 'IA DESATIVADA');
    setCls(hudState, 'pill wait');
    return;
  }

  const probPct = Math.round((Number(d.ai_prob) || 0) * 100);
  const thrPct = Math.round((Number(d.ai_threshold) || 0.5) * 100);
  const fault = Boolean(d.ai_fault);
  const ms = Number(d.ai_ms) || 0;

  setText(aiProbTxt, `${probPct}%`);
  const barW = `${Math.max(0, Math.min(100, probPct))}%`;
  if (aiBar.style.width !== barW) aiBar.style.width = barW;
  const thrL = `${Math.max(0, Math.min(100, thrPct))}%`;
  if (aiThrMark.style.left !== thrL) aiThrMark.style.left = thrL;
  setText(hudMs, `${ms} ms`);
  if (d.ai_model) setText(aiModelTxt, `Modelo: ${d.ai_model}`);
  if (typeof d.ai_events === 'number') setText(aiEventsTxt, `Alertas: ${d.ai_events} (#${d.ai_count || 0})`);

  if (fault){
    setText(aiB, `FALHA ${probPct}%`);
    setCls(aiB, 'b err');
    setCls(vidBox, 'vidbox fault');
    setCls(aiCard, 'card aicard fault');
    setText(aiTitle, 'FALHA NO PAVIMENTO DETECTADA');
    setCls(aiTitle, 'ai-title fault');
    setCls(aiBar, 'barfill fault');
    setText(hudState, `FALHA DETECTADA (${probPct}%)`);
    setCls(hudState, 'pill fault');
    if (!lastFault) playBeep();
  } else {
    setText(aiB, `Normal ${probPct}%`);
    setCls(aiB, 'b ok');
    setCls(vidBox, 'vidbox clean');
    setCls(aiCard, 'card aicard clean');
    setText(aiTitle, 'Pista normal (sem falha)');
    setCls(aiTitle, 'ai-title clean');
    setCls(aiBar, 'barfill');
    setText(hudState, `PISTA NORMAL (${probPct}%)`);
    setCls(hudState, 'pill clean');
  }
  lastFault = fault;
}

function startStream(){
  camOk = false;
  streamStartMs = Date.now();
  lastCamFrames = -1;
  setText(camB, 'Câm ...');
  setCls(camB, 'b err');
  rawImg.src = `http://${host}:81/stream?t=${Date.now()}`;
}

function markCamOk(){
  if (!camOk){ camOk = true; setText(camB, 'Câm OK'); setCls(camB, 'b ok'); }
}

rawImg.onload = () => { markCamOk(); layoutView(); };
rawImg.onerror = () => {
  camOk = false;
  setText(camB, 'Sem Câm');
  setCls(camB, 'b err');
  setTimeout(startStream, 2000);
};

// O navegador decodifica e exibe o MJPEG nativamente; rotação feita só por CSS (GPU),
// sem redesenhar canvas a cada frame. Recalcula o layout apenas quando algo muda.
function layoutView(){
  const sw = rawImg.naturalWidth || 320, sh = rawImg.naturalHeight || 240;
  const swap = (rotDeg % 180) !== 0;
  const dw = swap ? sh : sw, dh = swap ? sw : sh;
  const maxW = Math.max(100, vidBox.clientWidth);
  const maxH = Math.max(120, window.innerHeight * 0.46);
  const k = Math.min(maxW / dw, maxH / dh);
  stage.style.width = `${Math.round(dw * k)}px`;
  stage.style.height = `${Math.round(dh * k)}px`;
  rawImg.style.width = `${Math.round(sw * k)}px`;
  rawImg.style.height = `${Math.round(sh * k)}px`;
  rawImg.style.transform = `translate(-50%,-50%) rotate(${rotDeg}deg)`;
  setText(fpsTxt, `${dw}x${dh}`);
}

function checkCam(){
  const nw = rawImg.naturalWidth, nh = rawImg.naturalHeight;
  if (nw > 0 && nh > 0){
    markCamOk();
    if (nw !== lastNatW || nh !== lastNatH){ lastNatW = nw; lastNatH = nh; layoutView(); }
  }
}

// Watchdog: se a ESP32 parar de enviar frames (Wi-Fi oscilou, aba em segundo plano, etc.)
// reabre o /stream automaticamente em vez de deixar a imagem congelada.
function watchStream(d){
  if (typeof d.cam_frames !== 'number' || document.hidden) return;
  const now = Date.now();
  if (d.cam_frames !== lastCamFrames){ lastCamFrames = d.cam_frames; lastCamFramesMs = now; return; }
  if ((now - streamStartMs) > 6000 && (now - lastCamFramesMs) > 4000){
    setMsg('Vídeo parado — reconectando stream...');
    startStream();
  }
}

function connectWs(){
  try {
    ws = new WebSocket(`ws://${host}:82`);
    ws.onopen = () => { wsB.textContent = 'WS OK'; wsB.className = 'b ok'; };
    ws.onclose = () => { wsB.textContent = 'WS OFF'; wsB.className = 'b err'; setTimeout(connectWs, 1500); };
    ws.onerror = () => { try{ ws.close(); }catch{} };
    ws.onmessage = (ev) => {
      try { const d = JSON.parse(ev.data); watchStream(d); updateAiUi(d); } catch {}
    };
  } catch { setTimeout(connectWs, 1500); }
}

function calcMotors(){
  const m = Number(spd.value);
  const thrM = (keys.w ? m : 0) - (keys.s ? m : 0);
  const trn = (keys.d ? m : 0) - (keys.a ? m : 0);
  const cl = v => Math.max(-255, Math.min(255, Math.round(v)));
  return {left: cl(thrM + trn), right: cl(thrM - trn)};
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
thr.oninput = () => {
  const v = Number(thr.value);
  thrVal.textContent = `${v}%`;
  aiThrMark.style.left = `${v}%`;
  if (ws && ws.readyState === 1){
    ws.send(JSON.stringify({ai_threshold: v}));
  }
};
beepBtn.onclick = () => {
  beepOn = !beepOn;
  beepBtn.textContent = `Som Alerta: ${beepOn ? 'ON' : 'OFF'}`;
  beepBtn.classList.toggle('on', beepOn);
  if (beepOn) playBeep();
};
rotBtn.onclick = () => { rotDeg = (rotDeg + 90) % 360; rotBtn.textContent = `Girar: ${rotDeg}°`; layoutView(); };
document.getElementById('recamBtn').onclick = startStream;

function tsName(){
  const d = new Date(), p = (n,l=2) => String(n).padStart(l,'0');
  return `${d.getFullYear()}${p(d.getMonth()+1)}${p(d.getDate())}_${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}_${p(d.getMilliseconds(),3)}`;
}

function captureBlob(cb){
  if (!camOk){ setMsg('Aguardando vídeo da câmera...'); return; }
  // Desenha no canvas só no momento da foto (resolução nativa + rotação atual)
  const sw = rawImg.naturalWidth, sh = rawImg.naturalHeight;
  if (!sw || !sh) return;
  const swap = (rotDeg % 180) !== 0;
  const dw = swap ? sh : sw, dh = swap ? sw : sh;
  if (snapCanvas.width !== dw || snapCanvas.height !== dh){ snapCanvas.width = dw; snapCanvas.height = dh; }
  try {
    snapCtx.setTransform(1, 0, 0, 1, 0, 0);
    snapCtx.translate(dw / 2, dh / 2);
    snapCtx.rotate(rotDeg * Math.PI / 180);
    snapCtx.drawImage(rawImg, -sw / 2, -sh / 2);
  } catch { return; }
  snapCanvas.toBlob(blob => { if (blob) cb(blob); }, 'image/jpeg', 0.95);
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

layoutView();
startStream();
connectWs();
setInterval(checkCam, 500);
window.addEventListener('resize', layoutView);
document.addEventListener('visibilitychange', () => { if (!document.hidden) startStream(); });
// Heartbeat de motores só enquanto houver tecla pressionada (parada já é enviada no soltar)
setInterval(() => { if (keys.w || keys.a || keys.s || keys.d) sendMotors(); }, 150);
</script>
</body>
</html>
)rawliteral";

#endif // ROVER_WEB_UI_H
