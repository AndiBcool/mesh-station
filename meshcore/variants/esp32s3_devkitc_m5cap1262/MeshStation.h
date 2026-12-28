// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
#pragma once
// Mesh-Station fuer den MeshCore Room Server (nur mit -D MESHSTATION_WEB, eingebunden aus main.cpp)
//
//  - WLAN: Zugangsdaten kommen aus dem NVS-Bereich "meshstation" (wssid / wpsk). Meshtastic legt sie dort
//    bei jedem Start ab (variant.cpp), damit MeshCore dasselbe WLAN nutzt, ohne eigene Eingabe.
//  - Uhrzeit per NTP -> rtc_clock (Zeitstempel der Raum-Beitraege stimmen dann).
//  - Webseite auf Port 80: Status, Funkstatistik, Raum-Beitraege, Clients, Aktionen, Umschalten auf Meshtastic.
//  - Display: vier Infoseiten im Wechsel (Station / Funk / Raum / GPS).
//  - GPS: beim ersten Start einmal eingeschaltet; die erste stabile Position wird als feste
//    Stationsposition gespeichert (wie "gps setloc") und per Advert gesendet. GPS stellt auch die Uhr.
//
// Braucht: meshcore/patches/meshstation-hooks.patch (MyMesh.h, main.cpp, UITask.cpp).

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>
#include <esp_sntp.h>
#include <esp_ota_ops.h>
#include "DualBoot.h"
#include "MeshStationUpdate.h"
#include "MeshStationAuth.h"

#ifndef MESHSTATION_HOSTNAME
#define MESHSTATION_HOSTNAME "mesh-station"
#endif
#ifndef MESHSTATION_PAGE_MS
#define MESHSTATION_PAGE_MS 5000
#endif

static WebServer ms_web(80);
static bool ms_wifi_configured = false;
static bool ms_web_started = false;
static bool ms_time_synced = false;
static uint32_t ms_restart_at = 0;   // millis(), 0 = nicht geplant
static uint32_t ms_next_ntp_check = 0;
static char ms_ssid[33];
static DualbootOta ms_ota;                // laufender Firmware-Upload (Update per WLAN)
static const char* ms_time_src = "";      // "NTP" oder "GPS"
static bool ms_pos_checked = false;       // Position nach dem ersten guten Fix einmal uebernommen?

// GPS (ATGM336H auf der Cap): nur wenn beim Start erkannt
static LocationProvider* msGps() {
  return sensors.isGPSDetected() ? sensors.getLocationProvider() : nullptr;
}

// Stationaere Station: die erste stabile GPS-Position wird als feste Position gespeichert
// (wie "gps setloc"). Adverts senden dann diese Position (Modus "prefs"), ohne GPS-Zittern.
static bool msSavePosition(bool force) {
  LocationProvider* g = msGps();
  if (g == nullptr) return false;
  LocationProvider::LastFix f = g->getLastFix();
  if (!f.valid || (f.latitude == 0 && f.longitude == 0)) return false;
  NodePrefs* p = the_mesh.getNodePrefs();
  if (!force && (p->node_lat != 0 || p->node_lon != 0)) return false;
  p->node_lat = f.latitude / 1000000.0;
  p->node_lon = f.longitude / 1000000.0;
  p->getGpsPrefs()->applyGuardReference(sensors);
  the_mesh.savePrefs();
  the_mesh.sendSelfAdvertisement(2000, true);
  Serial.printf("Mesh-Station: Position per GPS gespeichert (%.5f, %.5f)\n", p->node_lat, p->node_lon);
  return true;
}

static void msGpsLoop() {
  LocationProvider* g = msGps();
  if (g == nullptr) return;
  if (!ms_time_synced && g->isValid() && !g->waitingTimeSync()) {
    ms_time_synced = true;
    ms_time_src = "GPS";
    Serial.printf("Mesh-Station: Uhr per GPS gestellt (%u)\n", (unsigned)rtc_clock.getCurrentTime());
  }
  // Erst nach 60 s durchgehend gueltigem Fix uebernehmen (die Fix-Statistik zaehlt im Dauerbetrieb nicht hoch)
  static uint32_t valid_since = 0;
  if (!ms_pos_checked) {
    if (!g->isValid()) {
      valid_since = 0;
    } else if (valid_since == 0) {
      valid_since = millis() | 1;
    } else if (millis() - valid_since > 60000UL) {
      ms_pos_checked = true;
      msSavePosition(false);
    }
  }
}

// ------------------------------------------------------------------ Hilfen

struct MsStats {
  unsigned batt_mv = 0, uptime = 0, errors = 0, queue = 0;
  int noise = 0, rssi = 0;
  float snr = 0;
  unsigned tx_air = 0, rx_air = 0;
  unsigned recv = 0, sent = 0, flood_tx = 0, direct_tx = 0, flood_rx = 0, direct_rx = 0, recv_err = 0;
  char core[200], radio[200], packets[200];
};

static void msReadStats(MsStats& s) {
  s.core[0] = s.radio[0] = s.packets[0] = 0;
  the_mesh.formatStatsReply(s.core);
  the_mesh.formatRadioStatsReply(s.radio);
  the_mesh.formatPacketStatsReply(s.packets);
  sscanf(s.core, "{\"battery_mv\":%u,\"uptime_secs\":%u,\"errors\":%u,\"queue_len\":%u}",
         &s.batt_mv, &s.uptime, &s.errors, &s.queue);
  sscanf(s.radio, "{\"noise_floor\":%d,\"last_rssi\":%d,\"last_snr\":%f,\"tx_air_secs\":%u,\"rx_air_secs\":%u}",
         &s.noise, &s.rssi, &s.snr, &s.tx_air, &s.rx_air);
  sscanf(s.packets, "{\"recv\":%u,\"sent\":%u,\"flood_tx\":%u,\"direct_tx\":%u,\"flood_rx\":%u,\"direct_rx\":%u,\"recv_errors\":%u}",
         &s.recv, &s.sent, &s.flood_tx, &s.direct_tx, &s.flood_rx, &s.direct_rx, &s.recv_err);
}

static int msNumPosts() {
  int n = 0;
  for (int i = 0; i < the_mesh.msPostCapacity(); i++)
    if (the_mesh.msPostAt(i).post_timestamp != 0) n++;
  return n;
}

static int msActiveClients(uint32_t within_secs) {
  uint32_t now = rtc_clock.getCurrentTime();
  int n = 0;
  ClientACL& acl = the_mesh.msAcl();
  for (int i = 0; i < acl.getNumClients(); i++) {
    ClientInfo* c = acl.getClientByIdx(i);
    if (c->last_activity && now - c->last_activity < within_secs) n++;
  }
  return n;
}

static void msHex(char* out, const uint8_t* b, int n) {
  static const char* h = "0123456789abcdef";
  for (int i = 0; i < n; i++) { out[i * 2] = h[b[i] >> 4]; out[i * 2 + 1] = h[b[i] & 15]; }
  out[n * 2] = 0;
}

static void msJsonStr(String& out, const char* s) {
  out += '"';
  for (; *s; s++) {
    char c = *s;
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
    else out += c;
  }
  out += '"';
}

static void msFmtUptime(char* out, size_t n, unsigned secs) {
  unsigned d = secs / 86400, h = (secs / 3600) % 24, m = (secs / 60) % 60;
  if (d) snprintf(out, n, "%ud %02u:%02u", d, h, m);
  else snprintf(out, n, "%02u:%02u:%02u", h, m, secs % 60);
}

// ------------------------------------------------------------------ Webseite

static const char MS_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mesh-Station (MeshCore)</title>
<style>
:root{--bg:#0f1419;--panel:#171e26;--line:#263241;--txt:#e6edf3;--dim:#8b98a8;--acc:#4fb3ff;--ok:#3ecf8e;--warn:#f5a524;--bad:#f06464}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--txt);font:15px/1.45 system-ui,Segoe UI,Roboto,sans-serif}
header{display:flex;align-items:center;gap:12px;padding:12px 18px;border-bottom:1px solid var(--line);background:var(--panel)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad)}.dot.on{background:var(--ok)}
h1{font-size:17px;margin:0}.sub{color:var(--dim);font-size:13px}main{max-width:1100px;margin:0 auto;padding:16px}
h2{font-size:14px;text-transform:uppercase;letter-spacing:.05em;color:var(--dim);margin:22px 0 8px}
.cards{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:10px}
.card{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:10px 12px}
.card .k{font-size:12px;color:var(--dim);text-transform:uppercase}.card .v{font-size:20px;font-weight:600}.card .s{font-size:12px;color:var(--dim)}
.box{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:12px}
.post{border-bottom:1px solid var(--line);padding:8px 2px}.post:last-child{border:0}.post .m{font-size:12px;color:var(--dim)}
.post.sys .m b{color:var(--acc)}table{width:100%;border-collapse:collapse}td,th{text-align:left;padding:6px;border-bottom:1px solid var(--line);font-size:14px}
th{color:var(--dim);font-weight:500;font-size:12px;text-transform:uppercase}
form{display:flex;gap:8px;margin-top:10px}input{flex:1;background:var(--bg);border:1px solid var(--line);color:var(--txt);border-radius:6px;padding:8px}
button{background:var(--acc);color:#04121f;border:0;border-radius:6px;padding:8px 14px;font-weight:600;cursor:pointer}
button.sec{background:none;border:1px solid var(--line);color:var(--txt)}button.warn{background:none;border:1px solid var(--warn);color:var(--warn)}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(210px,1fr));gap:10px 14px;margin:0}
.grid label{display:flex;flex-direction:column;gap:4px;font-size:12px;color:var(--dim)}
.grid label.chk{flex-direction:row;align-items:center;gap:8px;font-size:14px;color:var(--txt)}
.grid input,.grid select{background:var(--bg);border:1px solid var(--line);color:var(--txt);border-radius:6px;padding:7px;font:inherit;font-size:14px}
.grid input[type=checkbox]{flex:none;width:18px;height:18px}
.log{background:var(--bg);border:1px solid var(--line);border-radius:6px;padding:8px;max-height:260px;overflow:auto;white-space:pre-wrap;font:13px/1.4 ui-monospace,Consolas,monospace;margin:10px 0 0}
.empty{color:var(--dim);padding:10px}.btns{display:flex;flex-wrap:wrap;gap:8px}
</style></head><body>
<header><div class="dot" id="dot"></div><div><h1 id="name">Mesh-Station</h1><div class="sub" id="hsub">MeshCore Room Server</div></div><button class="sec" id="langbtn" type="button" title="Sprache / Language" style="margin-left:auto">EN</button></header>
<main>
<div id="updbanner" style="display:none;background:var(--panel);border:1px solid var(--warn);border-radius:8px;padding:10px 12px;margin-bottom:12px"></div>
<div class="cards" id="cards"></div>
<h2>Raum &ndash; Beitr&auml;ge</h2>
<div class="box"><div id="posts" class="empty">lade &hellip;</div>
<form id="pf"><input id="pt" maxlength="150" placeholder="Beitrag als Station in den Raum schreiben &hellip;"><button>Senden</button></form></div>
<h2>Angemeldete Clients</h2>
<div class="box"><table><thead><tr><th>ID</th><th>Rechte</th><th>Zuletzt aktiv</th></tr></thead><tbody id="cl"></tbody></table></div>
<h2>Funk</h2><div class="cards" id="radio"></div>
<h2>GPS &amp; Position</h2><div class="cards" id="gps"></div>
<p class="sub" id="gpsnote"></p>
<h2>Einstellungen</h2>
<div class="box">
<div id="pwwarn" class="sub" style="color:var(--warn);display:none;margin-bottom:8px">&#9888; Das Admin-Passwort ist noch der Standard &bdquo;password&ldquo;. Bitte unten ein eigenes setzen &ndash; damit kann sonst jeder in Funkreichweite die Station fernsteuern.</div>
<form id="cf" class="grid">
<label>Name<input id="c_name" maxlength="31"></label>
<label>Besitzer-Info<input id="c_owner" maxlength="119" placeholder="optional, z. B. Kontakt"></label>
<label>Admin-Passwort<input id="c_pw" type="password" maxlength="15" placeholder="leer = unver&auml;ndert" autocomplete="new-password"></label>
<label>Raum-Passwort (G&auml;ste)<input id="c_guest" type="password" maxlength="15" placeholder="leer = unver&auml;ndert" autocomplete="new-password"></label>
<label>Frequenz (MHz)<input id="c_freq" type="number" step="0.001" min="150" max="2500"></label>
<label>Bandbreite (kHz)<select id="c_bw"><option>62.5</option><option>125</option><option>250</option><option>500</option></select></label>
<label>Spreizfaktor<select id="c_sf"><option>7</option><option>8</option><option>9</option><option>10</option><option>11</option><option>12</option></select></label>
<label>Coding Rate<select id="c_cr"><option>5</option><option>6</option><option>7</option><option>8</option></select></label>
<label>Sendeleistung (dBm)<input id="c_tx" type="number" min="-9" max="22"></label>
<label>Advert alle (min, 0 = aus)<input id="c_advint" type="number" min="0" max="240"></label>
<label>Flood-Advert alle (h, 0 = aus)<input id="c_fadvint" type="number" min="0" max="168"></label>
<label>Position im Advert<select id="c_advloc"><option value="none">keine</option><option value="prefs">feste Position</option><option value="share">live vom GPS</option></select></label>
<label>Breite (Lat)<input id="c_lat" type="number" step="0.000001"></label>
<label>L&auml;nge (Lon)<input id="c_lon" type="number" step="0.000001"></label>
<label class="chk"><input type="checkbox" id="c_repeat"> Pakete weiterleiten (Repeater)</label>
<label class="chk"><input type="checkbox" id="c_gps"> GPS an</label>
</form>
<div class="btns" style="margin-top:10px"><button id="csave">Speichern</button><button class="sec" id="creload">Zur&uuml;cksetzen</button></div>
<p class="sub">&Auml;nderungen an Frequenz, Bandbreite, Spreizfaktor oder Coding Rate gelten erst nach einem Neustart. Alle Ger&auml;te im Netz m&uuml;ssen dieselben Funkwerte haben, sonst h&ouml;ren sie die Station nicht mehr.</p>
<pre id="clog" class="log" style="display:none"></pre>
</div>
<h2>Konsole</h2>
<div class="box">
<pre id="con" class="log">MeshCore-Befehle wie per USB oder als Admin in der App, z. B. <b>ver</b>, <b>get radio</b>, <b>neighbors</b>, <b>stats-packets</b>, <b>gps</b>, <b>clock</b>.
</pre>
<form id="conf"><input id="conin" placeholder="Befehl eingeben &hellip;" autocomplete="off" spellcheck="false"><button>Senden</button></form>
</div>
<h2>Passwort für die Webseiten</h2>
<div class="box"><p class="sub">Schützt Umschalten, Neustart, Firmware-Upload und die MeshCore-Einstellungen. Es gilt für beide Firmwares; Home Assistant braucht es dann auch. Nachrichten und Status bleiben ohne Passwort lesbar.</p>
<p class="sub" id="pwstate">…</p>
<div style="display:flex;flex-wrap:wrap;gap:8px"><input id="newpw" type="password" maxlength="32" placeholder="neues Passwort (6 bis 32 Zeichen)" autocomplete="new-password" style="flex:1 1 220px;background:var(--bg);border:1px solid var(--line);color:var(--txt);border-radius:6px;padding:8px;font:inherit">
<button class="sec" id="pwset">Setzen</button><button class="sec" id="pwclear" style="display:none">Entfernen</button></div>
</div>
<h2>Aktionen</h2>
<div class="box"><div class="btns">
<button class="sec" id="adv">Advert senden</button>
<button class="sec" id="sl">GPS-Position &uuml;bernehmen</button>
<button class="sec" id="rb">Neu starten</button>
<button class="warn" id="db">Zur&uuml;ck zu Meshtastic</button></div>
<h3 style="font-size:14px;margin:16px 0 6px">Neue offizielle Versionen</h3>
<div class="sub" id="updinfo">&hellip;</div>
<div class="btns" style="margin-top:6px"><button class="sec" id="updchk">Jetzt pr&uuml;fen</button></div>
<h3 style="font-size:14px;margin:16px 0 6px">Meshtastic aktualisieren (per WLAN)</h3>
<div class="sub" id="fwinfo">&hellip;</div>
<form id="of" style="flex-wrap:wrap;align-items:center"><input type="file" id="ofile" accept=".bin" style="flex:1 1 260px">
<label class="sub" style="display:flex;gap:6px;align-items:center"><input type="checkbox" id="osw" style="flex:none"> danach zu Meshtastic wechseln</label>
<button id="obtn">Hochladen</button></form>
<progress id="oprog" max="100" value="0" style="width:100%;display:none;margin-top:8px"></progress>
<div class="sub" id="omsg"></div>
<p class="sub">Datei: <code>meshtastic-…-update.bin</code> aus dem Release (nicht die <code>factory.bin</code>). MeshCore selbst aktualisierst du von der Meshtastic-Seite aus.</p>
<p class="sub">Die Station l&auml;uft gerade mit MeshCore. Nach dem Umschalten ist sie unter derselben Adresse wieder mit der Meshtastic-Seite erreichbar (ca. 30&nbsp;s).</p></div>
</main>
<script>
const BASE='',$=id=>document.getElementById(id);
// ---- Sprache: Browsersprache, umschaltbar ueber den Knopf DE/EN. L() fuer Texte im Code, TR fuer Texte im HTML
const EN=(localStorage.getItem('ms_lang')||(navigator.language||'de').slice(0,2))!=='de',LOC=EN?'en-GB':'de-DE';
const L=(d,e)=>EN?e:d;
const T=s=>{const p=String(s).split(' | ');return p[EN?1:0]||p[0]};   // Antworten der Station: "deutsch | english"
function translate(TR){document.documentElement.lang=EN?'en':'de';const b=document.getElementById('langbtn');b.textContent=EN?'DE':'EN';
 b.onclick=()=>{localStorage.setItem('ms_lang',EN?'de':'en');location.reload()};if(!EN)return;
 const w=document.createTreeWalker(document.body,NodeFilter.SHOW_TEXT);let n;
 while(n=w.nextNode()){if(n.parentNode.nodeName==='SCRIPT')continue;const k=n.data.replace(/\s+/g,' ').trim();if(TR[k]!==undefined)n.data=n.data.replace(/^(\s*)[^]*?(\s*)$/,(m,a,z)=>(a&&' ')+TR[k]+(z&&' '))}
 document.querySelectorAll('[placeholder],[title]').forEach(e=>{for(const a of['placeholder','title'])if(TR[e.getAttribute(a)])e.setAttribute(a,TR[e.getAttribute(a)])})}
// ---- Stationspasswort (optional): im Browser gemerkt, als eigener HTTP-Kopf mitgeschickt
let PW=localStorage.getItem('ms_pw')||'';
const hdr=()=>PW?{'X-Station-Password':PW}:{};
const setPw=p=>{PW=p;if(p)localStorage.setItem('ms_pw',p);else localStorage.removeItem('ms_pw')};
async function auth(){let again=false;for(;;){let r;
 try{r=await fetch(BASE+'/dualboot/auth',{method:'POST',headers:hdr()})}catch(e){alert(L('Station nicht erreichbar.','Station not reachable.'));return false}
 if(r.status!==401)return true;
 const p=prompt((again?L('Das Passwort stimmt nicht. ','Wrong password. '):'')+L('Passwort der Station:','Station password:'));
 if(p===null)return false;again=true;if(/^[!-~]+$/.test(p.trim()))setPw(p.trim())}}
async function changePw(clear){const i=document.getElementById('newpw'),p=i.value.trim();
 if(!clear&&!/^[!-~]{6,32}$/.test(p)){alert(L('Bitte 6 bis 32 Zeichen, ohne Umlaute und Leerzeichen.','Please use 6 to 32 ASCII characters without spaces.'));return}
 if(clear&&!confirm(L('Passwort wirklich entfernen? Dann kann wieder jeder im WLAN die Station umschalten.','Really remove the password? Anyone on the Wi-Fi can then switch the station again.')))return;
 if(!await auth())return;
 try{const r=await fetch(BASE+'/dualboot/password'+(clear?'?clear=1':''),{method:'POST',headers:clear?hdr():{...hdr(),'X-Station-New-Password':p}});
 if(r.ok){setPw(clear?'':p);i.value='';showPw(!clear)}alert(T(await r.text()))}catch(e){alert(L('Station nicht erreichbar.','Station not reachable.'))}}
function showPw(on){document.getElementById('pwstate').textContent=on?L('Ein Passwort ist gesetzt.','A password is set.'):L('Zurzeit ist kein Passwort gesetzt.','No password is set at the moment.');document.getElementById('pwclear').style.display=on?'':'none'}
const TR={
 'Passwort für die Webseiten':'Password for the web pages',
 'Schützt Umschalten, Neustart, Firmware-Upload und die MeshCore-Einstellungen. Es gilt für beide Firmwares; Home Assistant braucht es dann auch. Nachrichten und Status bleiben ohne Passwort lesbar.':'Protects switching, restart, firmware upload and the MeshCore settings. It applies to both firmwares; Home Assistant then needs it too. Messages and status stay readable without a password.',
 'neues Passwort (6 bis 32 Zeichen)':'new password (6 to 32 characters)','Setzen':'Set','Entfernen':'Remove',
 'Neue offizielle Versionen':'New official versions','Jetzt prüfen':'Check now','Hochladen':'Upload','Aktionen':'Actions','Einstellungen':'Settings','Senden':'Send','Datei:':'File:',
 'Raum – Beiträge':'Room – posts','lade …':'loading …','Beitrag als Station in den Raum schreiben …':'Write a post to the room as the station …','Angemeldete Clients':'Logged-in clients','Rechte':'Rights','Zuletzt aktiv':'Last active','Funk':'Radio',
 '⚠ Das Admin-Passwort ist noch der Standard „password“. Bitte unten ein eigenes setzen – damit kann sonst jeder in Funkreichweite die Station fernsteuern.':'⚠ The admin password is still the default “password”. Please set your own below, otherwise anyone in radio range can control the station.',
 'Besitzer-Info':'Owner info','optional, z. B. Kontakt':'optional, e.g. contact','Admin-Passwort':'Admin password','leer = unverändert':'empty = unchanged','Raum-Passwort (Gäste)':'Room password (guests)','Frequenz (MHz)':'Frequency (MHz)','Bandbreite (kHz)':'Bandwidth (kHz)','Spreizfaktor':'Spreading factor','Coding Rate':'Coding rate','Sendeleistung (dBm)':'TX power (dBm)',
 'Advert alle (min, 0 = aus)':'Advert every (min, 0 = off)','Flood-Advert alle (h, 0 = aus)':'Flood advert every (h, 0 = off)','Position im Advert':'Position in advert','keine':'none','feste Position':'fixed position','live vom GPS':'live from GPS','Breite (Lat)':'Latitude','Länge (Lon)':'Longitude','Pakete weiterleiten (Repeater)':'Relay packets (repeater)','GPS an':'GPS on',
 'Speichern':'Save','Zurücksetzen':'Reset',
 'Änderungen an Frequenz, Bandbreite, Spreizfaktor oder Coding Rate gelten erst nach einem Neustart. Alle Geräte im Netz müssen dieselben Funkwerte haben, sonst hören sie die Station nicht mehr.':'Changes to frequency, bandwidth, spreading factor or coding rate take effect after a restart. All devices in the network need the same radio values, otherwise they can no longer hear the station.',
 'Konsole':'Console','MeshCore-Befehle wie per USB oder als Admin in der App, z. B.':'MeshCore commands as over USB or as admin in the app, e.g.','Befehl eingeben …':'Enter command …','Advert senden':'Send advert','GPS-Position übernehmen':'Use GPS position','Neu starten':'Restart','Zurück zu Meshtastic':'Back to Meshtastic',
 'Meshtastic aktualisieren (per WLAN)':'Update Meshtastic (over Wi-Fi)','danach zu Meshtastic wechseln':'switch to Meshtastic afterwards','aus dem Release (nicht die':'from the release (not the','). MeshCore selbst aktualisierst du von der Meshtastic-Seite aus.':'). MeshCore itself is updated from the Meshtastic page.',
 'Die Station läuft gerade mit MeshCore. Nach dem Umschalten ist sie unter derselben Adresse wieder mit der Meshtastic-Seite erreichbar (ca. 30 s).':'The station is currently running MeshCore. After switching, the Meshtastic page is available at the same address again (about 30 s).'};
translate(TR);
const esc=s=>String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const card=(k,v,s)=>`<div class="card"><div class="k">${k}</div><div class="v">${v}</div><div class="s">${s||''}</div></div>`;
function dur(s){const d=Math.floor(s/86400),h=Math.floor(s/3600)%24,m=Math.floor(s/60)%60;return d?`${d} ${L('T','d')} ${h} h`:h?`${h} h ${m} min`:`${m} min`}
const past=x=>L('vor '+x,x+' ago');
function ago(t,now){if(!t)return'&ndash;';const d=now-t;return d<60?L('gerade eben','just now'):past(d<3600?Math.floor(d/60)+' min':d<86400?Math.floor(d/3600)+' h':Math.floor(d/86400)+L(' T',' d'))}
function ts(t,ok){return ok?new Date(t*1000).toLocaleString(LOC,{day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'}):L('Zeit unbekannt','time unknown')}
let last=null;
async function status(){
 try{const r=await(await fetch('/api/status')).json();last=r;$('dot').className='dot on';
  $('name').textContent=r.name;document.title=r.name+' (MeshCore)';
  $('hsub').textContent=`MeshCore ${r.fw} · Room Server · ${L('läuft seit','up')} ${dur(r.core.uptime_secs)}`;
  $('cards').innerHTML=card(L('Laufzeit','Uptime'),dur(r.core.uptime_secs),L('seit Neustart','since restart'))+
   card(L('Uhrzeit','Time'),r.time_ok?new Date(r.now*1000).toLocaleTimeString(LOC,{hour:'2-digit',minute:'2-digit'}):'&ndash;',r.time_ok?L('per '+r.time_src+' gestellt','set by '+r.time_src):L('noch nicht gestellt','not set yet'))+
   card(L('Beiträge','Posts'),r.room.posts,L(`gespeichert (max. ${r.room.capacity}), ${r.room.posted} seit Start`,`stored (max. ${r.room.capacity}), ${r.room.posted} since start`))+
   card('Clients',r.room.clients,`${r.room.active} ${L('aktiv','active')} (24 h)`)+
   card(L('WLAN','Wi-Fi'),r.wifi.rssi+' dBm',esc(r.wifi.ssid)+' · '+r.wifi.ip)+
   card(L('Fehler','Errors'),r.core.errors,L('Warteschlange ','Queue ')+r.core.queue_len);
  const a=r.radio,p=r.packets,up=Math.max(1,r.core.uptime_secs);
  $('radio').innerHTML=card(L('Frequenz','Frequency'),r.lora.freq.toFixed(3)+' MHz',`SF${r.lora.sf} · BW ${r.lora.bw} kHz · CR ${r.lora.cr} · ${r.lora.tx} dBm`)+
   card(L('Letztes Paket','Last packet'),p.recv?a.last_rssi+' dBm':'&ndash;',p.recv?`SNR ${a.last_snr.toFixed(1)} dB`:L('noch nichts empfangen','nothing received yet'))+
   card(L('Rauschen','Noise'),a.noise_floor+' dBm',L('Grundrauschen','Noise floor'))+
   card(L('Empfangen','Received'),p.recv,`Flood ${p.flood_rx} · ${L('direkt','direct')} ${p.direct_rx} · ${L('Fehler','errors')} ${p.recv_errors}`)+
   card(L('Gesendet','Sent'),p.sent,`Flood ${p.flood_tx} · ${L('direkt','direct')} ${p.direct_tx}`)+
   card(L('Sendezeit','Airtime'),(a.tx_air_secs/up*100).toFixed(2)+' %',`${a.tx_air_secs} s ${L('gesendet','sent')}, ${a.rx_air_secs} s ${L('empfangen','received')}`);
  gps(r);
 }catch(e){$('dot').className='dot'}
}
const deg=(v,p,n)=>Math.abs(v).toFixed(5)+'° '+(v>=0?p:n);
function gps(r){const g=r.gps,hasPos=r.pos_lat||r.pos_lon,adv=[L('aus','off'),'live (GPS)',L('feste Position','fixed position')][r.adv_loc]||'?';
 const osm=(la,lo)=>`<a style="color:var(--acc)" target="_blank" rel="noopener" href="https://www.openstreetmap.org/?mlat=${la}&mlon=${lo}#map=16/${la}/${lo}">${L('Karte','Map')}</a>`;
 let h='';
 if(!g.present)h=card('GPS',L('nicht gefunden','not found'),L('Modul antwortet nicht','Module does not respond'));
 else{
  h=card('GPS',!g.on?L('aus','off'):g.fix?'Fix'+(g.mode==3?' 3D':g.mode==2?' 2D':''):L('sucht …','searching …'),g.on?(g.fix?L('Position aktuell','Position current'):g.had_fix?L('Signal verloren','Signal lost'):L('noch kein Fix','no fix yet')):L('per CLI: gps on','via CLI: gps on'))+
   card(L('Satelliten','Satellites'),g.sats,g.ttff_ms?`${L('erster Fix nach','first fix after')} ${Math.round(g.ttff_ms/1000)} s`:'')+
   (g.had_fix?card(L('GPS-Position','GPS position'),deg(g.lat,'N','S'),deg(g.lon,L('O','E'),'W')+' · '+osm(g.lat,g.lon))+
    card(L('Höhe','Altitude'),Math.round(g.alt)+' m',L('über NN','above sea level'))+
    card(L('Letzter Fix','Last fix'),g.age<0?'–':g.age<60?L('gerade eben','just now'):past(Math.round(g.age/60)+' min'),''):'');
 }
 h+=card(L('Advert-Position','Advert position'),hasPos?deg(r.pos_lat,'N','S'):L('keine','none'),hasPos?deg(r.pos_lon,L('O','E'),'W')+L(' · Modus ',' · mode ')+adv:L('Modus ','mode ')+adv);
 $('gps').innerHTML=h;
 $('gpsnote').textContent=r.adv_loc==0?L('Die Station sendet keine Position ins Mesh.','The station does not send a position to the mesh.'):hasPos||r.adv_loc==1?L('Diese Position steht in den Adverts der Station: alle im MeshCore-Netz sehen sie auf der Karte.','This position is part of the station\'s adverts: everyone in the MeshCore network sees it on the map.'):L('Die erste stabile GPS-Position wird automatisch als Stationsposition gespeichert.','The first stable GPS position is saved as station position automatically.');
}
async function posts(){
 try{const r=await(await fetch('/api/posts')).json();
  $('posts').className=r.posts.length?'':'empty';
  $('posts').innerHTML=r.posts.length?r.posts.map(p=>`<div class="post${p.self?' sys':''}"><div class="m"><b>${p.self?'Station':esc(p.author)}</b> · ${ts(p.t,r.time_ok)}</div>${esc(p.text)}</div>`).join(''):L('Noch keine Beiträge im Raum. Beiträge liegen im Arbeitsspeicher und sind nach einem Neustart weg.','No posts in the room yet. Posts are kept in memory and are gone after a restart.');
  $('cl').innerHTML=r.clients.length?r.clients.map(c=>`<tr><td><code>${c.id}</code></td><td>${c.admin?'Admin':c.perms?L('Lesen/Schreiben','Read/write'):L('Gäste','Guests')}</td><td>${ago(c.last,r.now)}</td></tr>`).join(''):'<tr><td colspan="3" class="empty">'+L('Noch niemand angemeldet.','Nobody logged in yet.')+'</td></tr>';
 }catch(e){}
}
$('pf').onsubmit=async e=>{e.preventDefault();const t=$('pt').value.trim();if(!t)return;
 await fetch('/api/post',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'text='+encodeURIComponent(t)});$('pt').value='';posts()};
$('adv').onclick=async()=>{await fetch('/api/advert',{method:'POST'});alert(L('Advert gesendet.','Advert sent.'))};
$('sl').onclick=async()=>{if(!await auth()||!confirm(L('Aktuelle GPS-Position als Stationsposition speichern und Advert senden?','Save the current GPS position as station position and send an advert?')))return;
 const r=await fetch('/api/gps/setloc',{method:'POST',headers:hdr()});alert(T(await r.text()));status()};
function updHtml(u){if(!u||!u.versions)return'';
 const rel={meshtastic:t=>'https://github.com/meshtastic/firmware/releases/tag/'+t,meshcore:t=>'https://github.com/meshcore-dev/MeshCore/releases/tag/'+t};
 const row=(k,n)=>{const c=u.versions[k],l=u.latest[k];return `${n}: <b>${esc(c||'–')}</b> · ${L('neueste offizielle','latest official')}: `+(l?`<a style="color:var(--acc)" href="${rel[k](l)}" target="_blank" rel="noopener">${esc(l)}</a>`:'–')+(u.update[k]?' <b style="color:var(--warn)">⬆ '+L('neuer','newer')+'</b>':l&&c?' ✓':'')};
 const w=u.checked>1700000000?new Date(u.checked*1000).toLocaleString(LOC,{day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'}):L('noch nicht','not yet');
 return row('meshtastic','Meshtastic')+'<br>'+row('meshcore','MeshCore')+`<br>${L('Geprüft','Checked')}: ${w}${u.checking?L(' · prüfe gerade …',' · checking now …'):u.ok||!u.checked?'':L(' · letzte Prüfung fehlgeschlagen',' · last check failed')} ${L('(beim Start und täglich)','(at start and daily)')}`}
function updBanner(u){const b=document.getElementById('updbanner');if(!b||!u||!u.update)return;const n=[];
 if(u.update.meshtastic)n.push('Meshtastic '+esc(u.latest.meshtastic));if(u.update.meshcore)n.push('MeshCore '+esc(u.latest.meshcore));
 b.style.display=n.length?'':'none';b.innerHTML=n.length?`<b>${L('Neue offizielle Firmware','New official firmware')}: ${n.join(L(' und ',' and '))}</b><br><span style="color:var(--dim);font-size:13px">${L('Sie muss erst mit den Mesh-Station-Anpassungen gebaut werden, danach kommt sie wie gewohnt per WLAN drauf. Details unten bei den Versionen.','It has to be built with the Mesh-Station changes first and is then installed over Wi-Fi as usual. Details below under versions.')}</span>`:''}
async function fwinfo(){try{const r=await(await fetch('/dualboot/info')).json();
 $('updinfo').innerHTML=updHtml(r.updates);updBanner(r.updates);showPw(!!r.protected);
 const v=x=>x.fw=='MeshCore'?'MeshCore '+(last?last.fw:''):`${x.fw} ${esc(x.version)} (${L('gebaut','built')} ${esc(x.built)})`;
 $('fwinfo').innerHTML=`${L('Läuft','Running')}: <b>${v(r.running)}</b> · ${L('Zweite Firmware','Second firmware')}: `+(r.other?`<b>${v(r.other)}</b>`:L('<b>keine</b>','<b>none</b>'))+(r.other&&r.other.failed?`<br><b style="color:var(--warn)">⚠ ${L(r.other.fw+' lief beim letzten Start keine Minute stabil. Die Station ist deshalb zurückgewechselt.',r.other.fw+' did not run for a full minute after its last start, so the station switched back.')}</b>`:'')}catch(e){}}
$('updchk').onclick=async()=>{await fetch('/dualboot/checkupdates',{method:'POST'});$('updinfo').textContent=L('Prüfe … (dauert einige Sekunden)','Checking … (takes a few seconds)');setTimeout(fwinfo,15000)};
$('of').onsubmit=async e=>{e.preventDefault();const f=$('ofile').files[0];if(!f){alert(L('Bitte eine .bin-Datei wählen.','Please choose a .bin file.'));return}
 if(/factory/i.test(f.name)&&!confirm(L('Das sieht nach einer factory.bin aus, die wird abgelehnt. Trotzdem senden?','This looks like a factory.bin, which will be rejected. Send anyway?')))return;
 if(!confirm(`${f.name} (${Math.round(f.size/1024)} KB): `+L('als neue Meshtastic-Firmware schreiben? Die bisherige Meshtastic-Firmware wird dabei überschrieben.','write as new Meshtastic firmware? The current Meshtastic firmware will be overwritten.')))return;
 if(!await auth())return;
 const fd=new FormData();fd.append('file',f,f.name);const x=new XMLHttpRequest();
 x.open('POST','/dualboot/ota?switch='+($('osw').checked?1:0));if(PW)x.setRequestHeader('X-Station-Password',PW);$('oprog').style.display='';$('obtn').disabled=true;$('omsg').textContent=L('Übertrage …','Uploading …');
 x.upload.onprogress=ev=>{if(ev.lengthComputable){$('oprog').value=ev.loaded/ev.total*100;$('omsg').textContent=`${L('Übertrage','Uploading')} … ${Math.round(ev.loaded/ev.total*100)} %`}};
 x.onload=()=>{$('obtn').disabled=false;$('omsg').textContent=(x.status==200?'✔ ':'✖ ')+T(x.responseText);fwinfo();
  if(x.status==200&&$('osw').checked){$('dot').className='dot';setTimeout(()=>location.reload(),35000)}};
 x.onerror=()=>{$('obtn').disabled=false;$('omsg').textContent=L('✖ Verbindung abgebrochen – bitte erneut versuchen.','✖ Connection lost, please try again.')};x.send(fd)};
fwinfo();setInterval(fwinfo,600000);
$('rb').onclick=async()=>{if(await auth()&&confirm(L('Station neu starten?','Restart station?'))){await fetch('/api/reboot',{method:'POST',headers:hdr()});$('dot').className='dot'}};
$('db').onclick=async()=>{if(!await auth()||!confirm(L('Zurück zu Meshtastic umschalten?','Switch back to Meshtastic?')))return;
 const r=await fetch('/api/dualboot',{method:'POST',headers:hdr()});if(!r.ok){alert(T(await r.text()));return}
 $('dot').className='dot';$('hsub').textContent=L('Wechsle zu Meshtastic … Seite lädt in 30 s neu.','Switching to Meshtastic … page reloads in 30 s.');setTimeout(()=>location.reload(),30000)};
// ---- Einstellungen
let cfg=null;
const cli=async c=>{const r=await fetch('/api/cli',{method:'POST',headers:{...hdr(),'Content-Type':'application/x-www-form-urlencoded'},body:'cmd='+encodeURIComponent(c)});return (t=>r.ok&&t[0]!='('?t:(r.ok?'':'✖ ')+T(t))(await r.text())};
async function loadCfg(){try{cfg=await(await fetch('/api/config')).json();
 $('c_name').value=cfg.name;$('c_owner').value=cfg.owner;$('c_pw').value='';$('c_guest').value='';
 $('c_freq').value=cfg.freq.toFixed(3);$('c_bw').value=String(cfg.bw);$('c_sf').value=cfg.sf;$('c_cr').value=cfg.cr;$('c_tx').value=cfg.tx;
 $('c_advint').value=cfg.adv_int;$('c_fadvint').value=cfg.flood_adv_int;$('c_advloc').value=['none','share','prefs'][cfg.adv_loc]||'prefs';
 $('c_lat').value=cfg.lat;$('c_lon').value=cfg.lon;$('c_repeat').checked=cfg.repeat;$('c_gps').checked=cfg.gps_en;
 $('pwwarn').style.display=cfg.admin_default?'':'none'}catch(e){}}
$('creload').onclick=loadCfg;
$('csave').onclick=async()=>{if(!cfg)return;const v=id=>$(id).value.trim(),cmds=[];let radio=false;
 if(v('c_name')!=cfg.name)cmds.push('set name '+v('c_name'));
 if(v('c_owner')!=cfg.owner)cmds.push('set owner.info '+v('c_owner'));
 if(v('c_pw'))cmds.push('password '+v('c_pw'));
 if(v('c_guest'))cmds.push('set guest.password '+v('c_guest'));
 const f=+v('c_freq'),bw=+v('c_bw'),sf=+v('c_sf'),cr=+v('c_cr');
 if(Math.abs(f-cfg.freq)>0.0005||bw!=cfg.bw||sf!=cfg.sf||cr!=cfg.cr){radio=true;cmds.push(`set radio ${f},${bw},${sf},${cr}`)}
 if(+v('c_tx')!=cfg.tx)cmds.push('set tx '+(+v('c_tx')));
 if(+v('c_advint')!=cfg.adv_int)cmds.push('set advert.interval '+(+v('c_advint')));
 if(+v('c_fadvint')!=cfg.flood_adv_int)cmds.push('set flood.advert.interval '+(+v('c_fadvint')));
 if(v('c_advloc')!=(['none','share','prefs'][cfg.adv_loc]))cmds.push('set advert.loc '+v('c_advloc'));
 if(Math.abs(+v('c_lat')-cfg.lat)>1e-7)cmds.push('set lat '+v('c_lat'));
 if(Math.abs(+v('c_lon')-cfg.lon)>1e-7)cmds.push('set lon '+v('c_lon'));
 if($('c_repeat').checked!=cfg.repeat)cmds.push('set repeat '+($('c_repeat').checked?'on':'off'));
 if($('c_gps').checked!=cfg.gps_en)cmds.push($('c_gps').checked?'gps on':'gps off');
 if(!cmds.length){alert(L('Nichts geändert.','Nothing changed.'));return}
 if(!await auth())return;
 if(radio&&!confirm(L('Funkwerte ändern? Die Station hört danach nur noch Geräte mit denselben Werten.','Change the radio values? The station will then only hear devices with the same values.')))return;
 const log=$('clog');log.style.display='';log.textContent='';
 for(const c of cmds){const shown=c.replace(/^(password |set guest\.password ).*/,'$1••••');log.textContent+=`> ${shown}\n${(await cli(c)).replace(/password now: .*/,'password now: ••••')}\n`}
 await loadCfg();status();
 if(radio&&confirm(L('Funkwerte gespeichert. Jetzt neu starten, damit sie gelten?','Radio values saved. Restart now to apply them?'))){await fetch('/api/reboot',{method:'POST',headers:hdr()});$('dot').className='dot'}};
// ---- Konsole
$('conf').onsubmit=async e=>{e.preventDefault();const c=$('conin').value.trim();if(!c||!await auth())return;$('conin').value='';
 const con=$('con');con.textContent+=`> ${c}\n`;try{con.textContent+=(await cli(c))+'\n'}catch(x){con.textContent+=L('✖ keine Verbindung\n','✖ no connection\n')}con.scrollTop=con.scrollHeight};
$('pwset').onclick=()=>changePw(false);$('pwclear').onclick=()=>changePw(true);
loadCfg();
status();posts();setInterval(status,5000);setInterval(posts,10000);
</script></body></html>)HTML";

static void msHandleStatus() {
  MsStats s;
  msReadStats(s);
  NodePrefs* p = the_mesh.getNodePrefs();
  char buf[160];
  String o;
  o.reserve(900);
  o += "{\"name\":";
  msJsonStr(o, p->node_name);
  o += ",\"fw\":\"" FIRMWARE_VERSION "\"";
  snprintf(buf, sizeof(buf), ",\"now\":%u,\"time_ok\":%s", (unsigned)rtc_clock.getCurrentTime(), ms_time_synced ? "true" : "false");
  o += buf;
  o += ",\"core\":"; o += s.core;
  o += ",\"radio\":"; o += s.radio;
  o += ",\"packets\":"; o += s.packets;
  snprintf(buf, sizeof(buf), ",\"lora\":{\"freq\":%.3f,\"bw\":%g,\"sf\":%u,\"cr\":%u,\"tx\":%d}",
           p->freq, p->bw, p->sf, p->cr, p->tx_power_dbm);
  o += buf;
  snprintf(buf, sizeof(buf), ",\"room\":{\"posts\":%d,\"capacity\":%d,\"posted\":%u,\"pushes\":%u,\"clients\":%d,\"active\":%d}",
           msNumPosts(), the_mesh.msPostCapacity(), the_mesh.msNumPosted(), the_mesh.msNumPushes(),
           the_mesh.msAcl().getNumClients(), msActiveClients(86400));
  o += buf;
  o += ",\"wifi\":{\"ssid\":";
  msJsonStr(o, ms_ssid);
  snprintf(buf, sizeof(buf), ",\"ip\":\"%s\",\"rssi\":%d}", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  o += buf;
  snprintf(buf, sizeof(buf), ",\"time_src\":\"%s\"", ms_time_src);
  o += buf;
  LocationProvider* g = msGps();
  if (g == nullptr) {
    o += ",\"gps\":{\"present\":false";
  } else {
    LocationProvider::LastFix f = g->getLastFix();
    uint32_t age = g->getLastFixAge();
    char gb[320];
    snprintf(gb, sizeof(gb),
             ",\"gps\":{\"present\":true,\"on\":%s,\"fix\":%s,\"had_fix\":%s,\"sats\":%ld,\"mode\":%u,"
             "\"lat\":%.6f,\"lon\":%.6f,\"alt\":%.1f,\"age\":%ld,\"ttff_ms\":%u",
             g->isGpsOn() ? "true" : "false", g->isValid() ? "true" : "false", f.valid ? "true" : "false",
             g->satellitesCount(), f.fixMode, f.latitude / 1000000.0, f.longitude / 1000000.0, f.altitude / 1000.0,
             age == UINT32_MAX ? -1L : (long)age, (unsigned)g->getFixStats().lastTtffMs);
    o += gb;
  }
  snprintf(buf, sizeof(buf), "},\"pos_lat\":%.6f,\"pos_lon\":%.6f,\"adv_loc\":%u", p->node_lat, p->node_lon, p->advert_loc_policy);
  o += buf;
  snprintf(buf, sizeof(buf), ",\"heap_free\":%u,\"psram_free\":%u}", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
  o += buf;
  ms_web.sendHeader("Access-Control-Allow-Origin", "*");
  ms_web.send(200, "application/json", o);
}

static void msHandlePosts() {
  String o;
  o.reserve(4096);
  char buf[96], hex[17];
  snprintf(buf, sizeof(buf), "{\"now\":%u,\"time_ok\":%s,\"posts\":[", (unsigned)rtc_clock.getCurrentTime(), ms_time_synced ? "true" : "false");
  o += buf;
  bool first = true;
  for (int i = 0; i < the_mesh.msPostCapacity(); i++) {
    const PostInfo& p = the_mesh.msPostAt(i);
    if (p.post_timestamp == 0) continue;
    msHex(hex, p.author.pub_key, 4);
    snprintf(buf, sizeof(buf), "%s{\"t\":%u,\"author\":\"%s\",\"self\":%s,\"text\":", first ? "" : ",",
             (unsigned)p.post_timestamp, hex, the_mesh.msIsSelf(p.author) ? "true" : "false");
    o += buf;
    msJsonStr(o, p.text);
    o += '}';
    first = false;
  }
  o += "],\"clients\":[";
  ClientACL& acl = the_mesh.msAcl();
  for (int i = 0; i < acl.getNumClients(); i++) {
    ClientInfo* c = acl.getClientByIdx(i);
    msHex(hex, c->id.pub_key, 4);
    snprintf(buf, sizeof(buf), "%s{\"id\":\"%s\",\"perms\":%u,\"admin\":%s,\"last\":%u}", i ? "," : "", hex,
             c->permissions, c->isAdmin() ? "true" : "false", (unsigned)c->last_activity);
    o += buf;
  }
  o += "]}";
  ms_web.sendHeader("Access-Control-Allow-Origin", "*");
  ms_web.send(200, "application/json", o);
}

// Heikle Aktionen: optionales Stationspasswort pruefen (MeshStationAuth.h). false = Antwort ist schon gesendet.
static bool msAuthorized() {
  if (msaOk(ms_web.header(MSA_HEADER).c_str())) return true;
  ms_web.send(401, "text/plain; charset=utf-8", MSA_DENIED);
  return false;
}

// Letzter Raum-Beitrag, der nicht von der Station selbst stammt (nullptr = keiner)
static const PostInfo* msLastForeignPost() {
  for (int i = 0; i < the_mesh.msPostCapacity(); i++) {
    const PostInfo& p = the_mesh.msPostAt(i);
    if (p.post_timestamp != 0 && !the_mesh.msIsSelf(p.author)) return &p;
  }
  return nullptr;
}

// GET /dualboot/message: neueste empfangene Nachricht (gleiche Felder wie unter Meshtastic, fuer Home Assistant)
static void msHandleLastMessage() {
  const PostInfo* p = msLastForeignPost();
  String o;
  o.reserve(400);
  char buf[96], hex[9];
  snprintf(buf, sizeof(buf), "{\"id\":\"%u\",\"time\":%u,\"from\":", p ? (unsigned)p->post_timestamp : 0U,
           p && ms_time_synced ? (unsigned)p->post_timestamp : 0U);
  o += buf;
  if (p) msHex(hex, p->author.pub_key, 4);
  msJsonStr(o, p ? hex : "");
  o += ",\"channel\":";
  msJsonStr(o, p ? the_mesh.getNodePrefs()->node_name : "");
  o += ",\"text\":";
  msJsonStr(o, p ? p->text : "");
  o += '}';
  ms_web.send(200, "application/json", o);
}

// Kennzahlen fuer /dualboot/info, gleiche Felder wie unter Meshtastic. MeshCore misst die Kanalbelegung nicht
// laufend, deshalb hier der Durchschnitt seit dem Start (gesendet + empfangen).
static void msAppendStats(char* buf, size_t n) {
  MsStats s;
  msReadStats(s);
  float up = s.uptime ? s.uptime : 1;
  char f[260];
  snprintf(f, sizeof(f),
           "\"protected\":%s,\"stats\":{\"online\":%d,\"known\":%d,\"stored\":%d,\"channel_util\":%.2f,\"air_util_tx\":%.2f,"
           "\"rx\":%u,\"tx\":%u,\"uptime\":%u,\"wifi_rssi\":%d}",
           msaRequired() ? "true" : "false", msActiveClients(86400), the_mesh.msAcl().getNumClients(), msNumPosts(),
           (s.tx_air + s.rx_air) * 100.0f / up, s.tx_air * 100.0f / up, s.recv, s.sent, s.uptime, (int)WiFi.RSSI());
  msaAppendJson(buf, n, f);
}

static void msSetupWeb() {
  static const char* hdrs[] = {MSA_HEADER, MSA_HEADER_NEW};
  ms_web.collectHeaders(hdrs, 2);
  ms_web.on("/", HTTP_GET, []() { ms_web.send_P(200, "text/html; charset=utf-8", MS_PAGE); });
  ms_web.on("/api/status", HTTP_GET, msHandleStatus);
  ms_web.on("/api/posts", HTTP_GET, msHandlePosts);
  ms_web.on("/api/post", HTTP_POST, []() {
    String t = ms_web.arg("text");
    t.trim();
    if (t.length() == 0) { ms_web.send(400, "text/plain", "leer | empty"); return; }
    the_mesh.addSystemPost(t.c_str());
    ms_web.send(200, "text/plain", "ok");
  });
  ms_web.on("/api/advert", HTTP_POST, []() {
    the_mesh.sendSelfAdvertisement(500, true);
    ms_web.send(200, "text/plain", "ok");
  });
  // Einstellungen lesen (Passwoerter werden nicht ausgegeben)
  ms_web.on("/api/config", HTTP_GET, []() {
    NodePrefs* p = the_mesh.getNodePrefs();
    String o;
    o.reserve(600);
    o += "{\"name\":"; msJsonStr(o, p->node_name);
    o += ",\"owner\":"; msJsonStr(o, p->owner_info);
    char buf[300];
    snprintf(buf, sizeof(buf),
             ",\"lat\":%.6f,\"lon\":%.6f,\"freq\":%.3f,\"bw\":%g,\"sf\":%u,\"cr\":%u,\"tx\":%d,\"repeat\":%s,"
             "\"adv_loc\":%u,\"adv_int\":%u,\"flood_adv_int\":%u,\"gps_en\":%s,\"admin_default\":%s,\"guest_default\":%s}",
             p->node_lat, p->node_lon, p->freq, p->bw, p->sf, p->cr, p->tx_power_dbm, p->disable_fwd ? "false" : "true",
             p->advert_loc_policy, (unsigned)p->advert_interval * 2, (unsigned)p->flood_advert_interval,
             p->gps_enabled ? "true" : "false", strcmp(p->password, "password") == 0 ? "true" : "false",
             strcmp(p->guest_password, "hello") == 0 ? "true" : "false");
    o += buf;
    ms_web.send(200, "application/json", o);
  });
  // Ein MeshCore-Befehl wie an der USB-Konsole; Antwort als Text
  ms_web.on("/api/cli", HTTP_POST, []() {
    if (!msAuthorized()) return;
    String c = ms_web.arg("cmd");
    c.trim();
    if (c.length() == 0 || c.length() > 180) { ms_web.send(400, "text/plain; charset=utf-8", "Befehl fehlt oder zu lang | Command missing or too long"); return; }
    // Gefaehrliches nur per USB: Dateisystem loeschen, Schluessel setzen, eingebautes OTA (wuerde Meshtastic ueberschreiben)
    if (c == "erase" || c.startsWith("start ota") || c.startsWith("set prv.key") || c.startsWith("get prv.key")) {
      ms_web.send(403, "text/plain; charset=utf-8", "Dieser Befehl ist über die Webseite gesperrt (nur per USB). | This command is blocked on the web page (USB only).");
      return;
    }
    char cmd[192], reply[512];
    strncpy(cmd, c.c_str(), sizeof(cmd) - 1);
    cmd[sizeof(cmd) - 1] = 0;
    reply[0] = 0;
    the_mesh.handleCommand(0, cmd, reply);
    Serial.printf("Mesh-Station: Web-Befehl \"%s\" -> %s\n", c.c_str(), reply);
    ms_web.send(200, "text/plain; charset=utf-8", reply[0] ? reply : "(keine Antwort) | (no reply)");
  });
  ms_web.on("/api/gps/setloc", HTTP_POST, []() {
    if (!msAuthorized()) return;
    if (msSavePosition(true)) ms_web.send(200, "text/plain; charset=utf-8", "Position gespeichert, Advert folgt | Position saved, advert follows");
    else ms_web.send(409, "text/plain; charset=utf-8", "Noch kein GPS-Fix | No GPS fix yet");
  });
  ms_web.on("/api/reboot", HTTP_POST, []() {
    if (!msAuthorized()) return;
    ms_web.send(200, "text/plain", "Neustart ... | Restarting ...");
    ms_restart_at = millis() + 1500;
  });
  ms_web.on("/api/dualboot", HTTP_POST, []() {
    if (!msAuthorized()) return;
    const esp_partition_t* other = dualbootOtherSlot();
    if (!dualbootSelect(other)) {
      ms_web.send(500, "text/plain; charset=utf-8", "Keine gültige zweite Firmware gefunden | No valid second firmware found");
      return;
    }
    Serial.printf("Mesh-Station: wechsle per HTTP auf %s\n", other->label);
    ms_web.send(200, "text/plain; charset=utf-8", "Wechsle zu Meshtastic ... | Switching to Meshtastic ...");
    ms_restart_at = millis() + 1500;
  });
  // Gleiche Adresse wie unter Meshtastic, damit Lesezeichen/Knopf dort auch hier funktionieren
  ms_web.on("/dualboot", HTTP_POST, []() {
    if (!msAuthorized()) return;
    const esp_partition_t* other = dualbootOtherSlot();
    if (!dualbootSelect(other)) { ms_web.send(500, "text/plain; charset=utf-8", "Keine gültige zweite Firmware gefunden | No valid second firmware found"); return; }
    ms_web.send(200, "text/plain", "Wechsle zu Meshtastic ... | Switching to Meshtastic ...");
    ms_restart_at = millis() + 1500;
  });
  // Update per WLAN: Meshtastic-firmware.bin in den anderen Slot schreiben (?switch=1: danach umschalten)
  ms_web.on("/dualboot/info", HTTP_GET, []() {
    static char buf[1300];
    dualbootInfoJson(buf, sizeof(buf));
    msuAppendToInfo(buf, sizeof(buf));
    msAppendStats(buf, sizeof(buf));
    ms_web.sendHeader("Access-Control-Allow-Origin", "*");
    ms_web.send(200, "application/json", buf);
  });
  ms_web.on("/dualboot/message", HTTP_GET, msHandleLastMessage);
  ms_web.on("/dualboot/auth", HTTP_POST, []() {   // nur pruefen, ob das Passwort stimmt
    if (msAuthorized()) ms_web.send(200, "text/plain", "ok");
  });
  ms_web.on("/dualboot/password", HTTP_POST, []() {
    const char* msg;
    int code = msaChange(ms_web.header(MSA_HEADER).c_str(), ms_web.header(MSA_HEADER_NEW).c_str(), ms_web.arg("clear") == "1", &msg);
    ms_web.send(code, "text/plain; charset=utf-8", msg);
  });
  ms_web.on("/dualboot/checkupdates", HTTP_POST, []() {
    msuState().checkNow = true;
    ms_web.sendHeader("Access-Control-Allow-Origin", "*");
    ms_web.send(200, "text/plain; charset=utf-8", "Prüfung gestartet | Check started");
  });
  ms_web.on("/dualboot/ota", HTTP_POST,
    []() {
      if (!msAuthorized()) { ms_ota = DualbootOta(); return; }
      if (!ms_ota.ok) {
        if (!ms_ota.err[0]) snprintf(ms_ota.err, sizeof(ms_ota.err), "Keine Datei empfangen | No file received");
        ms_web.send(400, "text/plain; charset=utf-8", ms_ota.err);
        ms_ota = DualbootOta();
        return;
      }
      String msg = String("Meshtastic ") + ms_ota.version + " (" + String((unsigned)(ms_ota.written / 1024)) + " KB)";
      String en = msg + " written.";
      msg += " geschrieben.";
      if (ms_web.arg("switch") == "1" && dualbootSelect(ms_ota.part)) {
        msg += " Wechsle jetzt zu Meshtastic ...";
        en += " Switching to Meshtastic ...";
        ms_restart_at = millis() + 1500;
      }
      Serial.printf("Mesh-Station: %s\n", msg.c_str());
      ms_web.send(200, "text/plain; charset=utf-8", msg + " | " + en);
      ms_ota = DualbootOta();
    },
    []() {
      HTTPUpload& up = ms_web.upload();
      msuUploadActive();   // waehrenddessen keine Update-Pruefung
      if (up.status == UPLOAD_FILE_START) {
        ms_ota = DualbootOta();
        // Ohne gueltiges Passwort nichts schreiben: ein gesetzter Fehler laesst alle Datenbloecke verwerfen
        if (!msaOk(ms_web.header(MSA_HEADER).c_str())) snprintf(ms_ota.err, sizeof(ms_ota.err), MSA_DENIED);
        Serial.printf("Mesh-Station: Firmware-Upload %s\n", up.filename.c_str());
      } else if (up.status == UPLOAD_FILE_WRITE) {
        dualbootOtaWrite(ms_ota, up.buf, up.currentSize, true);
      } else if (up.status == UPLOAD_FILE_END) {
        dualbootOtaEnd(ms_ota);
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        dualbootOtaAbort(ms_ota);
      }
    });
  ms_web.onNotFound([]() { ms_web.send(404, "text/plain", "nicht gefunden | not found"); });
  ms_web.begin();
  if (MDNS.begin(MESHSTATION_HOSTNAME)) MDNS.addService("http", "tcp", 80);   // http://mesh-station.local/
  ms_web_started = true;
  Serial.printf("Mesh-Station: Webseite auf http://%s/\n", WiFi.localIP().toString().c_str());
}

// ------------------------------------------------------------------ Display

static const char* msPageTitle(int page) {
  static const char* t[] = {"Station", "Funk", "Raum", "GPS"};
  return t[page];
}

bool meshstationRender(DisplayDriver* d) {
  const int pages = 4;
  int page = (millis() / MESHSTATION_PAGE_MS) % pages;
  MsStats s;
  msReadStats(s);
  NodePrefs* p = the_mesh.getNodePrefs();
  char line[40];

  d->setTextSize(1);
  d->setColor(UIColor::primary_txt);
  // Kopfzeile: Name links, Seitentitel und Seitenpunkte rechts
  d->setCursor(0, 0);
  d->drawTextEllipsized(0, 0, 76, p->node_name);
  d->drawTextRightAlign(d->width() - 16, 0, msPageTitle(page));
  for (int i = 0; i < pages; i++) {
    int x = d->width() - 12 + i * 4;
    if (i == page) d->fillRect(x, 2, 3, 3);
    else d->fillRect(x + 1, 3, 1, 1);
  }
  d->fillRect(0, 10, d->width(), 1);

  int y = 14;
  auto row = [&](const char* txt) { d->setCursor(0, y); d->print(txt); y += 10; };

  if (page == 0) {
    char up[20];
    msFmtUptime(up, sizeof(up), s.uptime);
    snprintf(line, sizeof(line), "Laeuft  %s", up); row(line);
    if (ms_time_synced) {
      time_t now = time(nullptr);
      struct tm lt;
      localtime_r(&now, &lt);
      snprintf(line, sizeof(line), "Uhr %02d:%02d %02d.%02d. %s", lt.tm_hour, lt.tm_min, lt.tm_mday, lt.tm_mon + 1, ms_time_src);
    } else {
      snprintf(line, sizeof(line), "Uhr     noch nicht gestellt");
    }
    row(line);
    if (WiFi.status() == WL_CONNECTED) {
      snprintf(line, sizeof(line), "WLAN    %d dBm", (int)WiFi.RSSI()); row(line);
      snprintf(line, sizeof(line), "%s", WiFi.localIP().toString().c_str()); row(line);
    } else {
      row(ms_wifi_configured ? "WLAN    verbinde ..." : "WLAN    nicht eingerichtet");
      row("");
    }
    snprintf(line, sizeof(line), "Fehler %u  Queue %u", s.errors, s.queue); row(line);
  } else if (page == 1) {
    snprintf(line, sizeof(line), "%.3f SF%u BW%g", p->freq, p->sf, p->bw); row(line);
    if (s.recv) snprintf(line, sizeof(line), "RSSI %d  SNR %.1f", s.rssi, s.snr);
    else snprintf(line, sizeof(line), "RSSI --  SNR --");
    row(line);
    snprintf(line, sizeof(line), "Rauschen %d dBm", s.noise); row(line);
    snprintf(line, sizeof(line), "RX %u  TX %u", s.recv, s.sent); row(line);
    unsigned upt = s.uptime ? s.uptime : 1;
    snprintf(line, sizeof(line), "Sendezeit %.2f%%", s.tx_air * 100.0f / upt); row(line);
  } else if (page == 3) {
    LocationProvider* g = msGps();
    if (g == nullptr) {
      row("kein GPS erkannt");
    } else if (!g->isGpsOn()) {
      row("GPS aus (CLI: gps on)");
    } else {
      LocationProvider::LastFix f = g->getLastFix();
      if (g->isValid()) snprintf(line, sizeof(line), "Fix %s Sat %ld", f.fixMode == 3 ? "3D" : f.fixMode == 2 ? "2D" : "ok", g->satellitesCount());
      else snprintf(line, sizeof(line), "suche ...  Sat %ld", g->satellitesCount());
      row(line);
      if (f.valid) {
        snprintf(line, sizeof(line), "%.5f %c", fabs(f.latitude / 1000000.0), f.latitude >= 0 ? 'N' : 'S'); row(line);
        snprintf(line, sizeof(line), "%.5f %c", fabs(f.longitude / 1000000.0), f.longitude >= 0 ? 'E' : 'W'); row(line);
        snprintf(line, sizeof(line), "Hoehe %.0f m", f.altitude / 1000.0); row(line);
      } else {
        row("noch keine Position");
      }
    }
    NodePrefs* np = the_mesh.getNodePrefs();
    if (np->advert_loc_policy != ADVERT_LOC_NONE && (np->node_lat != 0 || np->node_lon != 0)) row("Advert: mit Position");
    else row("Advert: ohne Position");
  } else {
    snprintf(line, sizeof(line), "Beitraege %d/%d", msNumPosts(), the_mesh.msPostCapacity()); row(line);
    snprintf(line, sizeof(line), "Clients %d  aktiv %d", the_mesh.msAcl().getNumClients(), msActiveClients(86400)); row(line);
    const PostInfo& last = the_mesh.msPostAt(0);
    if (last.post_timestamp != 0) {
      char ascii[MAX_POST_TEXT_LEN + 1];
      d->translateUTF8ToBlocks(ascii, last.text, sizeof(ascii));
      d->setCursor(0, y);
      d->printWordWrap(ascii, d->width());
    } else {
      row("Noch keine Beitraege");
    }
  }
  return true;
}

// ------------------------------------------------------------------ Start / Schleife

static void meshstationBegin() {
  Preferences prefs;
  // GPS ist in MeshCore ab Werk aus. Beim ersten Start mit erkanntem GPS einmal einschalten;
  // spaeter per CLI ("gps off") gewaehlte Einstellungen bleiben danach unangetastet.
  if (sensors.isGPSDetected() && prefs.begin("meshstation", false)) {
    if (!prefs.getBool("mcgps", false)) {
      the_mesh.getNodePrefs()->getGpsPrefs()->setGpsEnabled(sensors, true);
      the_mesh.savePrefs();
      prefs.putBool("mcgps", true);
      Serial.println("Mesh-Station: GPS eingeschaltet");
    }
    prefs.end();
  }
  Serial.printf("Mesh-Station: GPS %s\n", sensors.isGPSDetected() ? "erkannt" : "nicht gefunden");

  String ssid, psk;
  if (prefs.begin("meshstation", true)) {
    ssid = prefs.getString("wssid", "");
    psk = prefs.getString("wpsk", "");
    prefs.end();
  }
  if (ssid.length() == 0) {
    Serial.println("Mesh-Station: keine WLAN-Daten (einmal Meshtastic mit WLAN starten)");
    return;
  }
  strncpy(ms_ssid, ssid.c_str(), sizeof(ms_ssid) - 1);
  msuBegin(false, FIRMWARE_VERSION);   // Hinweis auf neue offizielle Versionen (GitHub, beim Start + taeglich)
  ms_wifi_configured = true;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(MESHSTATION_HOSTNAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), psk.c_str());
  WiFi.setSleep(false);
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
  Serial.printf("Mesh-Station: verbinde mit WLAN \"%s\"\n", ms_ssid);
}

// Nach einem Wechsel laeuft diese Firmware erst auf Probe (siehe DualBoot.h)
DUALBOOT_DEFER_CONFIRM

static void meshstationLoop() {
  dualbootLoopAlive();
  if (ms_restart_at && (int32_t)(millis() - ms_restart_at) >= 0) {
    delay(100);
    esp_restart();
  }
  msGpsLoop();
  if (!ms_wifi_configured) return;

  if (WiFi.status() == WL_CONNECTED) {
    if (!ms_web_started) msSetupWeb();
    ms_web.handleClient();

    if ((int32_t)(millis() - ms_next_ntp_check) >= 0) {
      ms_next_ntp_check = millis() + (ms_time_synced ? 3600000UL : 5000UL);
      // Die MeshCore-Uhr (ESP32RTCClock) ist die Systemzeit und startet auf einem festen Datum 2024.
      // Erst wenn SNTP wirklich synchronisiert hat, gilt die Zeit als richtig.
      if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED || (ms_time_synced && time(nullptr) > 1750000000)) {
        time_t now = time(nullptr);
        uint32_t rtc = rtc_clock.getCurrentTime();
        if (!ms_time_synced || (rtc > (uint32_t)now ? rtc - now : now - rtc) > 30)
          rtc_clock.setCurrentTime((uint32_t)now);   // falls eine externe RTC benutzt wird
        if (strcmp(ms_time_src, "NTP") != 0) Serial.printf("Mesh-Station: Uhr per NTP gestellt (%u)\n", (unsigned)now);
        ms_time_synced = true;
        ms_time_src = "NTP";
      }
    }
  }
}
