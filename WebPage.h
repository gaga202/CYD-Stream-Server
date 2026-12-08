/**
 * Datei    WebPage.h
 *
 * Zweck    Die Weboberfläche als eine einzige HTML-Seite (HTML, CSS, JS).
 *          Sie holt sich Status und Einstellungen über /api/... (siehe WebUi.h).
 */
#pragma once

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>CYD-Stream</title>
<style>
:root{--bg:#10141c;--card:#1b2230;--line:#2c3648;--text:#e8ecf3;--dim:#8d99ad;--acc:#f5c542;--ok:#3ecf72;--btn:#2b3a55;--btnh:#38507a;--bad:#e5534b}
*{box-sizing:border-box}
body{margin:0;font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--text)}
header{background:#14306b;padding:12px 16px;display:flex;justify-content:space-between;align-items:center}
header h1{font-size:19px;margin:0}
header span{color:var(--dim);font-size:13px}
main{max-width:640px;margin:0 auto;padding:12px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px;margin-bottom:12px}
.card h2{font-size:14px;text-transform:uppercase;letter-spacing:.06em;color:var(--dim);margin:0 0 10px}
.artist{color:#7fb8ff}
.title{font-size:20px;font-weight:600;margin:2px 0 8px;word-break:break-word}
.meta{color:var(--dim);font-size:13px;display:flex;justify-content:space-between;gap:8px;flex-wrap:wrap}
.bar{height:6px;background:var(--line);border-radius:3px;overflow:hidden;margin:10px 0 4px}
.bar div{height:100%;background:#3b8cff;width:0}
.ctrl{display:flex;gap:8px;margin-top:12px}
button{background:var(--btn);color:var(--text);border:0;border-radius:8px;padding:10px 14px;font-size:15px;cursor:pointer}
button:hover{background:var(--btnh)}
button.on{background:#1f7a45}
button.warn{background:#6b2b2b}
.ctrl button{flex:1;font-size:18px}
.url{font-family:ui-monospace,Consolas,monospace;color:var(--acc);word-break:break-all;user-select:all}
table{width:100%;border-collapse:collapse}
td{padding:3px 0;vertical-align:top}
td:first-child{color:var(--dim);width:38%}
label{display:block;color:var(--dim);font-size:13px;margin:10px 0 3px}
input,select{width:100%;padding:9px 10px;border-radius:7px;border:1px solid var(--line);background:#0f141d;color:var(--text);font-size:15px}
.row{display:flex;gap:8px}.row>*{flex:1}
.check{display:flex;align-items:center;gap:8px;color:var(--text);margin-top:12px}
.check input{width:auto}
.hint{color:var(--dim);font-size:12px;margin-top:3px}
.banner{background:#4d3b0b;border:1px solid #8a6a12;border-radius:10px;padding:12px 16px;margin-bottom:12px}
.msg{margin-top:10px;font-size:14px}
.ok{color:var(--ok)}.bad{color:var(--bad)}
.hidden{display:none}
details summary{cursor:pointer;color:var(--dim);margin-top:12px}
.nets{display:flex;flex-direction:column;gap:6px;margin-top:8px}
.nets button{display:flex;justify-content:space-between;text-align:left;padding:9px 12px;font-size:15px}
.nets span{color:var(--dim);font-size:13px}
</style></head><body>
<header><h1 id="hname">CYD-Stream</h1><span id="hinfo"></span></header>
<main>

<div id="portal" class="banner hidden">
  <b>WLAN einrichten</b><br>
  Der Stream-Server ist noch mit keinem WLAN verbunden. WLAN auswählen, Passwort eingeben und speichern.
  Danach startet der CYD neu und verbindet sich. Die neue Adresse steht dann auf seinem Display.
</div>

<div id="now" class="card">
  <h2>Jetzt läuft</h2>
  <div class="artist" id="artist">&nbsp;</div>
  <div class="title" id="title">&nbsp;</div>
  <div class="bar"><div id="prog"></div></div>
  <div class="meta"><span id="elapsed">0:00</span><span id="track"></span><span id="duration"></span></div>
  <div class="meta" style="margin-top:6px"><span id="format"></span><span id="state"></span></div>
  <div class="ctrl">
    <button onclick="cmd('prev')" title="Zurück">&#9198;</button>
    <button id="bpause" onclick="cmd('pause')" title="Pause / Weiter">&#9208;</button>
    <button onclick="cmd('next')" title="Weiter">&#9197;</button>
    <button id="bshuffle" onclick="cmd('shuffle')" title="Zufall">&#128256;</button>
  </div>
</div>

<div id="info" class="card">
  <h2>Stream</h2>
  <div>Adresse für das Radio:</div>
  <div class="url" id="surl"></div>
  <table style="margin-top:10px">
    <tr><td>Hörer</td><td id="listeners">0</td></tr>
    <tr><td>FTP</td><td id="ftp"></td></tr>
    <tr><td>WLAN</td><td id="wifi"></td></tr>
    <tr><td>MQTT</td><td id="mqtt"></td></tr>
    <tr><td>Laufzeit</td><td id="uptime"></td></tr>
  </table>
  <div class="ctrl">
    <button onclick="cmd('rescan')">Playlist neu einlesen</button>
    <button class="warn" onclick="if(confirm('Neu starten?'))cmd('restart')">Neustart</button>
  </div>
</div>

<form id="cfg" class="card" onsubmit="save(event)">
  <h2>Einstellungen</h2>

  <label>WLAN (nur 2,4 GHz)</label>
  <div class="row">
    <input name="ssid" id="ssid" autocomplete="off" required>
    <button type="button" style="flex:0 0 auto" onclick="scan()">Suchen</button>
  </div>
  <div id="nets" class="nets"></div>
  <div class="hint" id="scanmsg"></div>
  <label>WLAN-Passwort</label>
  <input name="password" id="password" type="password" autocomplete="new-password">
  <div class="hint" id="pwhint"></div>

  <div id="more">
  <label>Sendername</label>
  <input name="name" id="name" maxlength="40">
  <div class="row">
    <div><label>Musikordner</label><input name="music_dir" id="music_dir"></div>
    <div><label>Stream-Port</label><input name="stream_port" id="stream_port" type="number" min="1" max="65535"></div>
  </div>
  <label class="check"><input type="checkbox" id="shuffle"> Zufallswiedergabe beim Start</label>
  <label>Display</label>
  <select name="rotation" id="rotation">
    <option value="3">Hochformat, USB-Buchse unten</option>
    <option value="1">Hochformat, USB-Buchse oben</option>
    <option value="2">Querformat, USB-Buchse links</option>
    <option value="0">Querformat, USB-Buchse rechts</option>
  </select>

  <details>
    <summary>Netzwerk (feste IP-Adresse)</summary>
    <label>Hostname</label><input name="hostname" id="hostname">
    <div class="row">
      <div><label>IP-Adresse (leer = DHCP)</label><input name="ip" id="ip" placeholder="192.168.178.60"></div>
      <div><label>Gateway</label><input name="gateway" id="gateway" placeholder="192.168.178.1"></div>
    </div>
    <div class="row">
      <div><label>Subnetz</label><input name="subnet" id="subnet"></div>
      <div><label>DNS (leer = Gateway)</label><input name="dns" id="dns"></div>
    </div>
  </details>

  <details>
    <summary>Zugang (FTP, Weboberfläche)</summary>
    <div class="row">
      <div><label>FTP-Benutzer</label><input name="ftp_user" id="ftp_user"></div>
      <div><label>FTP-Passwort</label><input name="ftp_password" id="ftp_password" type="password" autocomplete="new-password" placeholder="unverändert"></div>
    </div>
    <label>Passwort der Weboberfläche (Benutzer: admin)</label>
    <input name="web_password" id="web_password" type="password" autocomplete="new-password" placeholder="unverändert">
    <label class="check"><input type="checkbox" id="web_clear"> Passwortschutz der Weboberfläche entfernen</label>
  </details>

  <details>
    <summary>MQTT / Home Assistant</summary>
    <div class="row">
      <div style="flex:3"><label>Broker (leer = aus)</label><input name="mqtt_host" id="mqtt_host" placeholder="192.168.178.10 oder homeassistant.local"></div>
      <div style="flex:1"><label>Port</label><input name="mqtt_port" id="mqtt_port" type="number" min="1" max="65535"></div>
    </div>
    <div class="row">
      <div><label>Benutzer</label><input name="mqtt_user" id="mqtt_user" autocomplete="off"></div>
      <div><label>Passwort</label><input name="mqtt_password" id="mqtt_password" type="password" autocomplete="new-password" placeholder="unverändert"></div>
    </div>
    <label>Topic (leer = Hostname)</label><input name="mqtt_topic" id="mqtt_topic">
    <div class="hint">Home Assistant findet den CYD automatisch (MQTT-Integration, Discovery).</div>
  </details>
  </div>

  <div style="margin-top:16px"><button type="submit">Speichern und neu starten</button></div>
  <div class="msg" id="savemsg"></div>
</form>

</main>
<script>
const $=id=>document.getElementById(id);
let portal=false, cfgLoaded=false;

function mmss(ms){let s=Math.floor(ms/1000),h=Math.floor(s/3600),m=Math.floor(s/60)%60;s%=60;
  return (h?h+':'+String(m).padStart(2,'0'):m)+':'+String(s).padStart(2,'0');}
function dur(s){let d=Math.floor(s/86400),h=Math.floor(s/3600)%24,m=Math.floor(s/60)%60;return (d?d+' T ':'')+h+' h '+m+' min';}

// Statusabfrage nacheinander (nie mehrere gleichzeitig), mit Zeitlimit.
// So stauen sich keine Anfragen auf, wenn der CYD neu startet oder kurz
// nicht erreichbar ist - ein Schwall gleichzeitiger Anfragen beim
// Wiederverbinden würde seinen Speicher sprengen.
let polling=false;
async function poll(){
  if(polling) return;
  polling=true;
  const ok=await status();
  polling=false;
  setTimeout(poll, document.hidden?10000:(ok?1000:5000));
}
async function getJson(url,ms){
  const ac=new AbortController(), t=setTimeout(()=>ac.abort(),ms||4000);
  try{ return await (await fetch(url,{signal:ac.signal})).json(); } finally{ clearTimeout(t); }
}
async function status(){
  try{
    const s=await getJson('/api/status');
    portal = s.mode==='ap';
    $('portal').classList.toggle('hidden',!portal);
    $('now').classList.toggle('hidden',portal);
    $('info').classList.toggle('hidden',portal);
    $('more').classList.toggle('hidden',portal);
    $('hname').textContent=s.name||'CYD-Stream';
    document.title=s.name||'CYD-Stream';
    $('hinfo').textContent=s.ip||'';
    if(s.no_files){$('artist').textContent='Keine abspielbaren MP3-Dateien in';$('title').textContent=s.music_dir;}
    else{$('artist').innerHTML=s.artist?esc(s.artist):'&nbsp;';$('title').textContent=s.title||'';}
    $('elapsed').textContent=mmss(s.elapsed);
    $('duration').textContent=s.duration?mmss(s.duration):'';
    $('prog').style.width=s.duration?Math.min(100,100*s.elapsed/s.duration)+'%':'0';
    $('track').textContent=s.track_count?('Stück '+s.track_no+' / '+s.track_count):'';
    $('format').textContent=s.samplerate?(s.bitrate+' kbit/s · '+(s.samplerate/1000).toLocaleString('de')+' kHz · '+(s.channels==1?'Mono':'Stereo')):'';
    $('state').textContent=s.paused?'PAUSE':(s.shuffle?'Zufall':'der Reihe nach');
    $('bpause').innerHTML=s.paused?'&#9654;':'&#9208;';
    $('bpause').classList.toggle('on',s.paused);
    $('bshuffle').classList.toggle('on',s.shuffle);
    $('surl').textContent=s.stream_url;
    $('listeners').textContent=s.listeners;
    $('ftp').textContent='ftp://'+s.ip+'  Benutzer '+s.ftp_user+(s.ftp_active?'  (verbunden)':'');
    $('wifi').textContent=s.ssid+'  ('+s.rssi+' dBm)';
    $('mqtt').textContent=s.mqtt||'aus';
    $('uptime').textContent=dur(s.uptime);
    return true;
  }catch(e){$('hinfo').textContent='keine Verbindung';return false;}
}
function esc(t){const d=document.createElement('div');d.textContent=t;return d.innerHTML.replace(/"/g,'&quot;');}

async function cmd(c){
  await fetch('/api/cmd',{method:'POST',body:new URLSearchParams({c})});
  if(c==='restart'){$('hinfo').textContent='Neustart ...';return;}
}

async function loadCfg(){
  const c=await getJson('/api/config');
  for(const k of ['ssid','name','music_dir','stream_port','hostname','ip','gateway','subnet','dns','ftp_user','mqtt_host','mqtt_port','mqtt_user','mqtt_topic'])
    if($(k)) $(k).value=c[k]??'';
  $('rotation').value=c.rotation; $('shuffle').checked=c.shuffle;
  $('password').placeholder=c.password_set?'unverändert':'';
  $('pwhint').textContent=c.password_set?'Leer lassen, um das gespeicherte Passwort zu behalten.':'';
  cfgLoaded=true;
}

async function scan(){
  $('scanmsg').textContent='Suche WLANs ...';
  for(let i=0;i<20;i++){
    let r; try{ r=await getJson('/api/scan'); }catch(e){ r={scanning:true}; }
    if(!r.scanning){
      $('nets').innerHTML=r.networks.map(n=>'<button type="button" data-ssid="'+esc(n.ssid)+'">'+esc(n.ssid)+'<span>'+n.rssi+' dBm</span></button>').join('');
      for(const b of $('nets').children) b.onclick=()=>{$('ssid').value=b.dataset.ssid;$('password').focus();};
      $('scanmsg').textContent=r.networks.length?r.networks.length+' WLANs gefunden - antippen zum Übernehmen.':'Keine WLANs gefunden.';
      return;
    }
    await new Promise(ok=>setTimeout(ok,1000));
  }
  $('scanmsg').textContent='Keine Antwort von der WLAN-Suche.';
}

async function save(ev){
  ev.preventDefault();
  const f=new FormData($('cfg')), p=new URLSearchParams();
  for(const [k,v] of f){
    if(['password','ftp_password','web_password','mqtt_password'].includes(k) && v==='') continue;   // leer = unverändert
    if(portal && !['ssid','password'].includes(k)) continue;
    p.append(k,v);
  }
  if(!portal) p.append('shuffle',$('shuffle').checked?'ja':'nein');
  if($('web_clear').checked) p.set('web_password','');
  $('savemsg').className='msg'; $('savemsg').textContent='Speichere ...';
  try{
    const r=await (await fetch('/api/config',{method:'POST',body:p})).json();
    if(!r.ok) throw 0;
    $('savemsg').className='msg ok';
    $('savemsg').textContent = portal
      ? 'Gespeichert. Der CYD startet neu und verbindet sich mit dem WLAN. Verbinde dieses Gerät wieder mit deinem normalen WLAN - die neue Adresse steht auf dem Display des CYD.'
      : 'Gespeichert. Der CYD startet neu, die Seite lädt in 15 Sekunden neu.';
    if(!portal) setTimeout(()=>location.reload(),15000);
  }catch(e){$('savemsg').className='msg bad';$('savemsg').textContent='Speichern fehlgeschlagen.';}
}

poll(); loadCfg().then(()=>{ if(portal) scan(); });
</script>
</body></html>
)HTML";
