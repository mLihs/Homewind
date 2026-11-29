// The whole web interface of the prototype. Plain on purpose.
#pragma once
#include <Arduino.h>

static const char kPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Homewind Fan Setup Prototyp</title>
<style>
body{font:15px/1.45 system-ui,sans-serif;margin:16px;max-width:860px;color:#111}
h1{font-size:20px}h2{font-size:17px;margin-top:28px;border-top:1px solid #ccc;padding-top:14px}
input,button,select{font:inherit;padding:6px 8px;margin:3px 6px 3px 0}input{width:230px}
table{border-collapse:collapse;margin:8px 0;width:100%}td,th{border:1px solid #ccc;padding:4px 7px;text-align:left;font-size:14px}
#status{padding:8px 10px;background:#eef;border:1px solid #99c;margin:10px 0}#status.err{background:#fee;border-color:#c99}
pre{background:#f4f4f4;padding:8px;overflow:auto;font-size:12px}small{color:#555}img{border:1px solid #ccc;max-width:260px}
</style></head><body>
<h1>Homewind Fan Setup Prototyp</h1>
<p><small>Liest die Lüfterdaten aus der Xiaomi- und Dyson-Cloud. Es wird nichts gespeichert. Die Verbindung zu diesem Gerät ist
unverschlüsselt (HTTP im Heimnetz); das Dyson-Passwort geht von hier nur per HTTPS an Dyson.</small></p>
<div id="status">lädt …</div>
<div id="info"></div>

<h2>Dyson</h2>
<div>
<input id="email" type="email" placeholder="E-Mail" autocomplete="username">
<input id="country" value="DE" style="width:44px" title="Land"><input id="culture" value="de-DE" style="width:64px" title="Sprache">
<input id="ua" value="okhttp/4.12.0" title="User-Agent">
<button id="bcode">1. Code anfordern</button>
</div><div>
<input id="code" placeholder="Code aus der Mail" inputmode="numeric" autocomplete="one-time-code" style="width:150px">
<input id="pw" type="password" placeholder="Dyson-Passwort" autocomplete="current-password">
<button id="bverify">2. Anmelden und Geräte holen</button>
</div>
<table id="tdyson"></table>

<h2>Xiaomi</h2>
<div>
<select id="region" title="Region des Mi-Home-Kontos">
<option value="auto">Automatisch (alle Regionen, ~40 s)</option>
<option value="de">Europa (de)</option><option value="us">USA (us)</option><option value="sg">Singapur (sg)</option>
<option value="ru">Russland (ru)</option><option value="i2">Indien (i2)</option><option value="in">Indien (in)</option>
<option value="tw">Taiwan (tw)</option><option value="cn">China Festland (cn)</option>
</select>
<button id="bxiaomi">QR-Code anzeigen</button> <button id="bcancel">Abbrechen</button></div>
<div id="qr"></div>
<table id="txiaomi"></table>

<h2>Messwerte</h2>
<button id="blog">Messwerte laden</button> <button id="bclear">Listen leeren</button>
<pre id="log"></pre>

<script>
const $=id=>document.getElementById(id);
async function post(path,data){
  const body=new URLSearchParams(data||{});
  const r=await fetch(path,{method:'POST',headers:{'X-Homewind':'1'},body});
  if(!r.ok){$('status').textContent='Fehler '+r.status+': '+await r.text();$('status').className='err';}
  poll();
}
function table(el,head,rows){
  el.textContent='';if(!rows.length)return;
  const tr=el.insertRow();head.forEach(h=>{const th=document.createElement('th');th.textContent=h;tr.appendChild(th);});
  rows.forEach(r=>{const row=el.insertRow();r.forEach(c=>{row.insertCell().textContent=c;});});
}
let lastQr='',wasBusy=false;
async function loadLog(){try{$('log').textContent=await (await fetch('/api/log')).text();}catch(e){}}
async function poll(){
  let s;try{s=await (await fetch('/api/state')).json();}catch(e){return;}
  $('status').textContent=(s.busy?'⏳ ':'')+s.phase+(s.msg?': '+s.msg:'');
  $('status').className=s.error?'err':'';
  $('info').textContent='Selbsttest: '+s.selftest+' · Uhrzeit: '+(s.timeOk?'ok':'noch nicht gesetzt')+' · Heap frei: '+s.heap.free+
    ' · größter Block: '+s.heap.largest+' · Minimum seit Start: '+s.heap.minEver;
  table($('tdyson'),['Name','Modell','Seriennummer','Typ (MQTT)','Credential','Status'],
    s.dyson.map(d=>[d.name,d.model,d.serial,d.mqttType,d.credLen?d.credLen+' Zeichen':'–',d.support]));
  table($('txiaomi'),['Name','Modell','IP','Region','Token','online'],
    s.xiaomi.map(f=>[f.name,f.model,f.ip,f.server,f.token,f.online?'ja':'nein']));
  if(s.qr!==lastQr){
    lastQr=s.qr;$('qr').textContent='';
    if(s.qr){const i=document.createElement('img');i.src=s.qr;i.alt='QR';$('qr').appendChild(i);
      const p=document.createElement('p');p.textContent='Mit Mi Home scannen und bestätigen. ';
      const a=document.createElement('a');a.href=s.loginUrl;a.textContent='Oder diesen Link auf dem Handy öffnen';a.target='_blank';a.rel='noreferrer';
      p.appendChild(a);$('qr').appendChild(p);}
  }
  if(wasBusy&&!s.busy)loadLog();
  wasBusy=s.busy;
  ['bcode','bverify','bxiaomi'].forEach(b=>{$(b).disabled=s.busy;});
}
$('bcode').onclick=()=>post('/api/dyson/code',{email:$('email').value,country:$('country').value,culture:$('culture').value,ua:$('ua').value});
$('bverify').onclick=()=>{post('/api/dyson/verify',{code:$('code').value,password:$('pw').value});$('pw').value='';$('code').value='';};
$('bxiaomi').onclick=()=>post('/api/xiaomi/start',{region:$('region').value});
$('bcancel').onclick=()=>post('/api/cancel');
$('blog').onclick=loadLog;
$('bclear').onclick=()=>post('/api/clear');
setInterval(poll,1500);poll();
</script></body></html>)HTML";
