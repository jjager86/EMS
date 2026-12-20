#ifndef WEB_PAGES_H
#define WEB_PAGES_H

#include <pgmspace.h>

// Served from PROGMEM. CSS is shared; light/dark via prefers-color-scheme.
// Design: compact instrument-panel — card sections, tabular numbers,
// semantic state colors separate from the accent.

static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>EMS Status</title>
<style>
:root {
  --bg:#f4f6f8; --fg:#1c2733; --muted:#5c6b7a; --accent:#0e6ba8;
  --card:#ffffff; --line:#dde3ea;
  --good:#1c7c4a; --warn:#b07617; --bad:#b3261e;
  --chip-good:#e2f3e8; --chip-warn:#f8eeda; --chip-bad:#f9e5e3;
  --num:#22262a;
}
@media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642;
  --good:#4cc07e; --warn:#d9a23e; --bad:#e5736a;
  --chip-good:#1d3a29; --chip-warn:#3a2f1a; --chip-bad:#3f2624;
  --num:#e8ecef; color-scheme: dark;
}}
:root[data-theme="dark"] {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642;
  --good:#4cc07e; --warn:#d9a23e; --bad:#e5736a;
  --chip-good:#1d3a29; --chip-warn:#3a2f1a; --chip-bad:#3f2624;
  --num:#e8ecef; color-scheme: dark;
}
* { box-sizing: border-box; }
body { margin:0; background:var(--bg); color:var(--fg);
  font:14px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;
  padding:12px 16px calc(16px + env(safe-area-inset-bottom,0px)); }
main { max-width:720px; margin:0 auto; }
a { color:var(--accent); text-decoration:none; }
header { display:flex; justify-content:space-between; align-items:baseline;
  flex-wrap:wrap; gap:4px 12px; margin-bottom:12px; }
header h1 { font-size:18px; margin:0; letter-spacing:.2px; }
header .ip { color:var(--muted); font-variant-numeric:tabular-nums; }
nav { display:flex; gap:16px; margin-bottom:14px; font-weight:600; }
nav .here { color:var(--accent); border-bottom:2px solid var(--accent); padding-bottom:2px; }
.cards { display:grid; grid-template-columns:repeat(auto-fit,minmax(160px,1fr));
  gap:10px; margin-bottom:14px; }
.card { background:var(--card); border:1px solid var(--line); border-radius:8px;
  padding:12px 14px; min-width:0; }
.card h2 { font-size:11px; margin:0 0 6px; font-weight:600; color:var(--muted);
  text-transform:uppercase; letter-spacing:.08em; }
.card .v { font-size:24px; font-variant-numeric:tabular-nums; color:var(--num);
  line-height:1.1; word-break:break-all; }
.card .u { font-size:12px; color:var(--muted); margin-left:2px; }
.card .s { font-size:11px; color:var(--muted); margin-top:4px; }
.chip { display:inline-block; font-size:11px; font-weight:600; border-radius:99px;
  padding:2px 9px; }
.chip.g { background:var(--chip-good); color:var(--good); }
.chip.w { background:var(--chip-warn); color:var(--warn); }
.chip.b { background:var(--chip-bad); color:var(--bad); }
table { width:100%; border-collapse:collapse; font-variant-numeric:tabular-nums; }
th,td { text-align:left; padding:5px 14px 5px 0; border-bottom:1px solid var(--line);
  white-space:nowrap; }
td:last-child,th:last-child { padding-right:0; }
th { color:var(--muted); font-size:11px; text-transform:uppercase;
  letter-spacing:.08em; font-weight:600; }
td { font-variant-numeric:tabular-nums; }
.pos { color:var(--good); } .neg { color:var(--accent); }
footer { margin-top:16px; color:var(--muted); font-size:12px; }
</style>
</head>
<body>
<main>
<header>
  <h1>EMS Controller</h1>
  <span class="ip" id="ip">%IP%</span>
</header>
<nav>
  <span class="here">Status</span>
  <a href="/settings">Settings</a>
  <a href="/update">OTA Update</a>
</nav>

<div class="cards">
  <div class="card"><h2>Grid L1+L2+L3</h2>
    <div><span class="v" id="gsum">%GSUM%</span><span class="u">W</span></div>
    <div class="s" id="gtgt">target %GTGT% W</div></div>
  <div class="card"><h2>Battery</h2>
    <div><span class="v" id="bp">%BP%</span><span class="u">W</span></div>
    <div class="s" id="soc">SOC %SOC%%</div></div>
  <div class="card"><h2>Solar</h2>
    <div><span class="v" id="pv">%PV%</span><span class="u">W</span></div>
    <div class="s" id="invst">%INVST%</div></div>
  <div class="card"><h2>Links</h2>
    <div class="s" style="margin-top:8px"><span id="wifi">%WIFI%</span> · <span id="rssi">RSSI %RSSI%</span></div>
    <div class="s"><span id="heap">Heap %HEAP%</span> · <span id="up">up %UP%</span></div></div>
</div>

<div class="card" style="margin-bottom:14px">
<h2>Phases (import +)</h2>
<table>
<thead><tr><th>L1</th><th>L2</th><th>L3</th><th>Total</th><th>Source</th></tr></thead>
<tbody><tr><td id="l1">%L1%</td><td id="l2">%L2%</td><td id="l3">%L3%</td>
<td id="l1l3">%GSUM%</td><td id="msrc">%MSRC%</td></tr></tbody>
</table>
</div>

<div class="card">
<h2>Bus &amp; tasks</h2>
<table>
<thead><tr><th>Bus</th><th>State</th><th>API</th><th>State</th></tr></thead>
<tbody>
<tr><td>Sofar RS485</td><td>%INVBUS%</td><td>Auth</td><td>%APIAUTH%</td></tr>
<tr><td>Seplos RS485</td><td>%BMSBUS%</td><td>Setpoint</td><td>%APISET%</td></tr>
<tr><td>Meter RS485</td><td>%MTRBUS%</td><td>Debug</td><td>%DBGLVL%</td></tr>
</tbody>
</table>
</div>

<footer>%FW% · %DEV% · auto-refresh 5s</footer>
</main>
<script>
function txt(id,v){var e=document.getElementById(id);if(e)e.textContent=v;}
function fmtW(w){return (Math.round(w)).toLocaleString();}
function cls(v){return v>=0?'pos':'neg';}
function age(ms){ if(ms<60000) return Math.round(ms/1000)+'s';
  if(ms<3600000) return Math.round(ms/60000)+'m';
  return Math.round(ms/3600000)+'h'; }
fetch('/api/status').then(r=>r.json()).then(function(d){
  txt('gsum',fmtW(d.gsum)); txt('gtgt','target '+fmtW(d.gtgt)+' W');
  txt('bp',fmtW(d.bp)); txt('soc','SOC '+d.soc+'%');
  txt('pv',fmtW(d.pv)); txt('invst',d.invst);
  txt('l1',fmtW(d.l1)); txt('l2',fmtW(d.l2)); txt('l3',fmtW(d.l3));
  txt('msrc',d.msrc); txt('wifi',d.wifi); txt('rssi','RSSI '+d.rssi);
  txt('heap','Heap '+d.heap); txt('up','up '+age(d.up));
}).catch(function(){});
setTimeout(function(){location.reload();},5000);
</script>
</body>
</html>)rawliteral";

static const char SETTINGS_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>EMS Settings</title>
<style>
:root {
  --bg:#f4f6f8; --fg:#1c2733; --muted:#5c6b7a; --accent:#0e6ba8;
  --card:#ffffff; --line:#dde3ea; --good:#1c7c4a; --bad:#b3261e;
  --field:#ffffff; --num:#22262a;
}
@media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642; --good:#4cc07e; --bad:#e5736a;
  --field:#242e3a; --num:#e8ecef; color-scheme: dark;
}}
:root[data-theme="dark"] {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642; --good:#4cc07e; --bad:#e5736a;
  --field:#242e3a; --num:#e8ecef; color-scheme: dark;
}
* { box-sizing:border-box; }
body { margin:0; background:var(--bg); color:var(--fg);
  font:14px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;
  padding:12px 16px calc(16px + env(safe-area-inset-bottom,0px)); }
main { max-width:560px; margin:0 auto; }
a { color:var(--accent); text-decoration:none; }
header h1 { font-size:18px; margin:0 0 12px; }
nav { display:flex; gap:16px; margin-bottom:14px; font-weight:600; }
nav .here { color:var(--accent); border-bottom:2px solid var(--accent); padding-bottom:2px; }
nav a { color:var(--muted); }
.card { background:var(--card); border:1px solid var(--line); border-radius:8px;
  padding:14px 16px; margin-bottom:14px; }
.card h2 { font-size:11px; margin:0 0 10px; font-weight:600; color:var(--muted);
  text-transform:uppercase; letter-spacing:.08em; }
.row { display:flex; justify-content:space-between; align-items:center;
  gap:12px; padding:7px 0; border-bottom:1px solid var(--line); flex-wrap:wrap; }
.row:last-child { border-bottom:none; }
.row label { color:var(--fg); min-width:0; }
.row .hint { display:block; color:var(--muted); font-size:11px; margin-top:1px; }
.row input[type=number] { width:110px; padding:5px 7px; border:1px solid var(--line);
  border-radius:6px; background:var(--field); color:var(--fg);
  font-variant-numeric:tabular-nums; font-size:14px; }
.row input[type=checkbox] { width:18px; height:18px; }
.switch { display:flex; align-items:center; gap:10px; }
.actions { display:flex; gap:10px; margin-top:4px; }
button { padding:9px 16px; border-radius:6px; border:1px solid var(--accent);
  background:var(--accent); color:#fff; font-weight:600; font-size:14px; cursor:pointer; }
button.ghost { background:transparent; color:var(--accent); }
.msg { margin-top:10px; font-size:13px; min-height:18px; }
.msg.ok { color:var(--good); } .msg.err { color:var(--bad); }
footer { margin-top:12px; color:var(--muted); font-size:12px; }
</style>
</head>
<body>
<main>
<header><h1>EMS Controller</h1></header>
<nav>
  <a href="/">Status</a>
  <span class="here">Settings</span>
  <a href="/update">OTA Update</a>
</nav>

<form id="f" class="card">
<h2>Grid-sum control (L1+L2+L3 = target)</h2>
<div class="row"><label>Enable closed loop<span class="hint">off: measured-demand feedforward; import reserve still applies</span></label>
  <span class="switch"><input type="checkbox" id="en" %ENC%></span></div>
<div class="row"><label>Kp<span class="hint">proportional gain (W per W error)</span></label>
  <input type="number" id="kp" step="0.05" min="0" max="10" value="%KP%"></div>
<div class="row"><label>Ki<span class="hint">integral gain (W per W·s)</span></label>
  <input type="number" id="ki" step="0.01" min="0" max="5" value="%KI%"></div>
<div class="row"><label>EMA alpha<span class="hint">measurement smoothing 0..1 (higher = faster)</span></label>
  <input type="number" id="al" step="0.05" min="0.05" max="1" value="%AL%"></div>
<div class="row"><label>Integral clamp<span class="hint">anti-windup limit (W)</span></label>
  <input type="number" id="im" step="50" min="0" max="10000" value="%IM%"></div>
<div class="row"><label>Household import reserve<span class="hint">W, default 100; adjustable live and saved across restarts. Used by method 0. Only the EMS API can authorize battery export. PV surplus and brief transients may still export.</span></label>
  <input type="number" id="tg" step="1" min="0" max="5000" value="%TG%"></div>
<div class="actions">
  <button type="submit">Save</button>
  <button type="button" class="ghost" id="rst">Reset to defaults</button>
</div>
<div class="msg" id="m"></div>
</form>

<form id="d" class="card">
<h2>Diagnostics</h2>
<div class="row"><label>Debug level<span class="hint">0 minimal · 1 normal · 2 verbose</span></label>
  <input type="number" id="db" step="1" min="0" max="2" value="%DBG%"></div>
<div class="actions"><button type="submit">Save</button></div>
<div class="msg" id="md"></div>
</form>

<footer>Saved values persist in NVS and apply immediately (no reboot).</footer>
</main>
<script>
function val(id){return document.getElementById(id).value;}
function msg(id,t,ok){var e=document.getElementById(id);e.textContent=t;
  e.className='msg '+(ok?'ok':'err');}
document.getElementById('f').addEventListener('submit',function(ev){
  ev.preventDefault();
  fetch('/api/settings',{
    method:'POST',
    headers:{'Content-Type':'application/json'},
    body:JSON.stringify({
      en:document.getElementById('en').checked,
      kp:parseFloat(val('kp')),ki:parseFloat(val('ki')),
      al:parseFloat(val('al')),im:parseInt(val('im')),tg:parseInt(val('tg'))
    })
  }).then(r=>r.json()).then(function(j){
    msg('m', j.ok?'Saved — controller updated.':'Rejected: '+(j.err||'invalid value'), j.ok);
  }).catch(function(){msg('m','Save failed — check connection',false);});
});
document.getElementById('d').addEventListener('submit',function(ev){
  ev.preventDefault();
  fetch('/api/settings',{
    method:'POST',
    headers:{'Content-Type':'application/json'},
    body:JSON.stringify({db:parseInt(val('db'))})
  }).then(r=>r.json()).then(function(j){
    msg('md', j.ok?'Saved.':'Rejected: '+(j.err||'invalid value'), j.ok);
  }).catch(function(){msg('md','Save failed',false);});
});
document.getElementById('rst').addEventListener('click',function(){
  fetch('/api/settings',{method:'DELETE'})
  .then(r=>r.json()).then(function(j){
    if(j.ok) setTimeout(function(){location.reload();},400);
    msg('m', j.ok?'Defaults restored.':'Reset failed', j.ok);
  });
});
</script>
</body>
</html>)rawliteral";

static const char UPDATE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>EMS OTA Update</title>
<style>
:root {
  --bg:#f4f6f8; --fg:#1c2733; --muted:#5c6b7a; --accent:#0e6ba8;
  --card:#ffffff; --line:#dde3ea; --good:#1c7c4a; --bad:#b3261e; --field:#ffffff;
}
@media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642; --good:#4cc07e; --bad:#e5736a; --field:#242e3a;
  color-scheme: dark;
}}
:root[data-theme="dark"] {
  --bg:#141a21; --fg:#e3e8ee; --muted:#8b98a5; --accent:#5aa7d8;
  --card:#1d2530; --line:#2c3642; --good:#4cc07e; --bad:#e5736a; --field:#242e3a;
  color-scheme: dark;
}
* { box-sizing:border-box; }
body { margin:0; background:var(--bg); color:var(--fg);
  font:14px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;
  padding:12px 16px calc(16px + env(safe-area-inset-bottom,0px)); }
main { max-width:560px; margin:0 auto; }
a { color:var(--accent); text-decoration:none; }
header h1 { font-size:18px; margin:0 0 12px; }
nav { display:flex; gap:16px; margin-bottom:14px; font-weight:600; }
nav .here { color:var(--accent); border-bottom:2px solid var(--accent); padding-bottom:2px; }
nav a { color:var(--muted); }
.card { background:var(--card); border:1px solid var(--line); border-radius:8px;
  padding:14px 16px; margin-bottom:14px; }
.card h2 { font-size:11px; margin:0 0 10px; font-weight:600; color:var(--muted);
  text-transform:uppercase; letter-spacing:.08em; }
input[type=file] { display:block; width:100%; margin-bottom:10px;
  font:inherit; color:var(--fg); }
button { padding:9px 16px; border-radius:6px; border:1px solid var(--accent);
  background:var(--accent); color:#fff; font-weight:600; font-size:14px;
  cursor:pointer; }
progress { width:100%; height:12px; margin-top:12px; }
.note { color:var(--muted); font-size:12px; margin-top:10px; line-height:1.5; }
.msg { margin-top:10px; font-size:13px; min-height:18px; }
.msg.ok { color:var(--good); } .msg.err { color:var(--bad); }
</style>
</head>
<body>
<main>
<header><h1>EMS Controller</h1></header>
<nav>
  <a href="/">Status</a>
  <a href="/settings">Settings</a>
  <span class="here">OTA Update</span>
</nav>

<div class="card">
<h2>Browser upload</h2>
<form id="uf">
<input type="file" id="bin" accept=".bin" required>
<button type="submit" id="ub">Upload firmware</button>
<progress id="pr" value="0" max="100" hidden></progress>
<div class="msg" id="um"></div>
</form>
<div class="note">Running the <strong>%VARIANT%</strong> variant. Build with
<code>pio run -e %ENV%</code> and upload
<code>.pio/build/%ENV%/firmware.bin</code> (application only, not bootloader or partitions).
OTA capacity: %CAPACITY% bytes. Keep the same inverter variant; the device cannot
check Sofar versus Deye compatibility. A successful upload schedules a reboot;
check the firmware build below after reconnecting. ArduinoOTA also uses port 8266
and the OTA password (no username). Use only a trusted LAN or VPN, never expose
these unencrypted services to the Internet. Update during a safe maintenance
window: flashing can delay control tasks and reboot interrupts control.
Initial installation or partition changes require USB.</div>
</div>

<div class="card">
<h2>Current firmware</h2>
<div class="note" id="fw">%FW% · %DEV% · up %UP%</div>
</div>
</main>
<script>
document.getElementById('uf').addEventListener('submit',function(ev){
  ev.preventDefault();
  var f=document.getElementById('bin').files[0];
  if(!f){um('Choose a .bin first',false);return;}
  var x=new XMLHttpRequest();
  var pr=document.getElementById('pr'); pr.hidden=false;
  x.open('POST','/update');
  x.upload.onprogress=function(e){ if(e.lengthComputable)
    pr.value=Math.round(e.loaded*100/e.total); };
  x.onload=function(){
    if(x.status===200){um('Update applied — device rebooting…',true);
      setTimeout(function(){location.href='/';},12000);}
    else{um('Update failed (HTTP '+x.status+') — device keeps running old firmware',false);}
  };
  x.onerror=function(){um('Transfer error',false);};
  x.send(f);
});
function um(t,ok){var e=document.getElementById('um');e.textContent=t;
  e.className='msg '+(ok?'ok':'err');}
</script>
</body>
</html>)rawliteral";

#endif  // WEB_PAGES_H
