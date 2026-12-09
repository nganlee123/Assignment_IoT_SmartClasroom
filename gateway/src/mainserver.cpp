// Gateway web server (T07) + Wi-Fi mode handling (LAB4: AP -> STA -> AP).
//  GET  /                 monitoring + control page (live data, auto mode, alerts, LEDs, thresholds, calibration, OTA)
//  GET  /settings         Wi-Fi setup page
//  GET  /sensors          JSON used by the page and by the N06 dashboard (CORS open)
//  GET  /events           event log kept on the gateway (N06 dashboard)
//  GET  /api/config       current thresholds / switches
//  POST /api/config       JSON patch of the thresholds / switches (validated, stored in NVS)
//  POST /api/calibrate    ?what=dark|bright|distance
//  POST /toggle           ?led=1|2   (manual mode only)
//  POST /connect          ssid, pass (form fields, not in the URL)
//  POST /update           gateway firmware image (.bin)             -> reboot
//  POST /update_node?size=N   sensor-node firmware image relayed over ESP-NOW (T14, node side)
// State-changing endpoints and the pages themselves ask for HTTP Basic auth when WEB_PASS is set.
#include "mainserver.h"
#include "sensor_avg.h"
#include "levels.h"
#include "config.h"
#include "espnow_rx.h"
#include "version.h"
#include "events.h"
#include "ota_guard.h"
#include "secrets_include.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <atomic>

static std::atomic<bool> led1_state{false};
static std::atomic<bool> led2Requested{false};
bool isAPMode = true;

WebServer server(80);

unsigned long connect_start_ms = 0;
bool connecting = false;
#define WIFI_CONNECT_TIMEOUT_MS 20000UL     // WPA2 handshake + DHCP on a slow router can exceed 10 s

// The access point stays ON while the router is being tried (AP+STA), so the setup page can read the result.
// After a success it is switched off AP_GRACE_MS later (LAB4: STA only). The reason of a failure is kept here
// and shown by /settings; it is also printed on Serial.
static volatile uint8_t s_discReason = 0;
static String s_wifiFail;                    // "" = no failure to report
static uint32_t s_apOffAt = 0;               // millis() when the access point is switched off after a successful connect (0 = never)
#define AP_GRACE_MS 25000UL                  // keep the AP this long so the setup page can show the result
static const char *discReasonText(uint8_t r)
{
  switch (r) {
    case 0:   return "không nhận được phản hồi nào từ router";
    case 2: case 15: case 202: case 204:
              return "sai mật khẩu Wi-Fi (hoặc router dùng WPA3-only / WPA2-Enterprise)";
    case 201: return "không thấy mạng Wi-Fi này (sai tên? router chỉ phát 5 GHz? ESP32 chỉ bắt được 2.4 GHz)";
    case 203: case 205: return "router từ chối kết nối (lọc MAC? đã hết số thiết bị?)";
    default:  return "lỗi Wi-Fi khác (xem mã lý do trên Serial)";
  }
}
static void onWifiEvent(WiFiEvent_t ev, WiFiEventInfo_t info)
{
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    s_discReason = info.wifi_sta_disconnected.reason;
    Serial.printf("[WIFI] disconnected, reason=%u (%s)\n", (unsigned)s_discReason, discReasonText(s_discReason));
  }
}

void espnowReinit();   // espnow_rx.cpp

// ---------------------------------------------------------------- pages
static const char MAIN_PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="vi"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Smart Classroom Gateway</title>
<style>
  body{font-family:"Segoe UI",Arial,sans-serif;background:#f2f3f5;color:#333;margin:0;padding:14px}
  h1{font-size:1.4em;margin:0 0 10px} h2{font-size:1.05em;margin:0 0 8px}
  .wrap{max-width:760px;margin:0 auto}
  .card{background:#fff;border-radius:14px;box-shadow:0 2px 10px rgba(0,0,0,.08);padding:14px 16px;margin-bottom:12px}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:8px}
  .kv small{display:block;color:#667}.kv b{font-size:1.25em}
  .pill{display:inline-block;padding:1px 9px;border-radius:10px;background:#e8ecf1;font-size:.85em}
  .ok{background:#d6f5e3}.warn{background:#fff0c9}.bad{background:#ffd9d4}
  button{background:#1e90ff;color:#fff;border:none;border-radius:16px;padding:8px 16px;cursor:pointer;font-size:.95em;margin:3px}
  button:disabled{background:#aab}
  button.sec{background:#e6f3ff;color:#0766c8}
  label{display:flex;justify-content:space-between;align-items:center;gap:8px;margin:5px 0}
  input[type=number]{width:90px;padding:5px;border:1px solid #ccd;border-radius:8px}
  .cols{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:2px 18px}
  #msg{color:#0766c8;min-height:1.2em} .muted{color:#667;font-size:.85em}
</style></head><body><div class="wrap">
<h1>🏫 Smart Classroom Gateway</h1>

<div class="card"><h2>Dữ liệu <span class="muted">(TB của 10 mẫu)</span></h2>
 <div class="grid">
  <div class="kv"><small>🌡️ Nhiệt độ</small><b><span id="temp">-</span> °C</b> <span id="tl" class="pill"></span></div>
  <div class="kv"><small>💧 Độ ẩm</small><b><span id="hum">-</span> %</b> <span id="hl" class="pill"></span></div>
  <div class="kv"><small>☀️ Ánh sáng</small><b><span id="lpct">-</span> %</b> <span id="ll" class="pill"></span><br><span class="muted">ADC <span id="light">-</span></span></div>
  <div class="kv"><small>📏 Khoảng cách</small><b><span id="dist">-</span> cm</b></div>
  <div class="kv"><small>🏫 Phòng</small><b id="room">-</b></div>
  <div class="kv"><small>🌿 Môi trường</small><b id="env">-</b></div>
  <div class="kv"><small>🤖 AI</small><b id="ai">-</b></div>
  <div class="kv"><small>☁️ CoreIOT</small><b id="cloud">-</b></div>
 </div>
 <p class="muted">📡 Node: <b id="node">-</b> · RSSI <span id="rssi">-</span> dBm · mất gói <span id="loss">-</span>% (<span id="rx">0</span> nhận / <span id="lost">0</span> mất) · FW node <span id="nfw">-</span> · FW gateway <span id="fw">-</span></p>
</div>

<div class="card"><h2>Điều khiển</h2>
 <label><span>Chế độ tự động <span class="muted">(LED1 = môi trường cần chú ý, LED2 = phòng có hoạt động)</span></span><input type="checkbox" id="auto"></label>
 <div class="muted" id="automsg" role="status"></div>
 <label><span>Cảnh báo <span class="muted">(gửi cảnh báo và để RuleChain tạo alarm)</span></span><input type="checkbox" id="alerts"></label>
 <div><button id="b1" onclick="led(1)">💡 LED1: <span id="l1">OFF</span></button>
 <button id="b2" onclick="led(2)">💡 LED2: <span id="l2">OFF</span></button>
 <span class="muted" id="ledhint"></span></div>
 <div class="muted" id="ledmsg" role="status"></div>
</div>

<div class="card"><h2>Ngưỡng</h2><div class="cols" id="fields"></div>
 <p class="muted">Hiện diện: nền <b id="dbase">0</b> cm (0 = chưa hiệu chỉnh, dùng ngưỡng cố định). Ánh sáng: tối ADC <b id="ldark">-</b>, sáng ADC <b id="lbright">-</b> <span id="lcal"></span>.<br>Phải đặt <b>cả hai</b> mức TỐI và SÁNG (mỗi mức đợi ~20 s cho số liệu ổn định). Module có thể cho ADC <i>giảm</i> khi sáng hơn: không sao, hệ thống tự nhận.</p>
 <button onclick="saveCfg()">💾 Lưu ngưỡng</button>
 <button class="sec" onclick="cal('dark')">Đặt mức TỐI (che cảm biến)</button>
 <button class="sec" onclick="cal('bright')">Đặt mức SÁNG</button>
 <button class="sec" onclick="cal('reset_light')">↺ Đặt lại hiệu chỉnh ánh sáng</button>
 <button class="sec" onclick="cal('distance')">Đặt khoảng cách nền (phòng trống)</button>
</div>

<div class="card"><h2>Cập nhật firmware (OTA)</h2>
 <p class="muted">Gateway chạy bản <b id="fw2">-</b>. Chọn file .bin (build/.pio/.../firmware.bin).</p>
 <input type="file" id="fwgw" accept=".bin"> <button onclick="upload('gw')">Nạp cho GATEWAY</button><br>
 <input type="file" id="fwnode" accept=".bin"> <button onclick="upload('node')">Nạp cho NODE (qua ESP-NOW)</button>
</div>

<p><div id="msg"></div></p>
<button class="sec" onclick="location='/settings'">⚙️ Cài đặt Wi-Fi</button>
</div>
<script>
const $=id=>document.getElementById(id);
const F=[['t_cold','Lạnh dưới (°C)'],['t_caution','Chú ý từ (°C)'],['t_warning','Cảnh báo từ (°C)'],['t_danger','Nguy hiểm từ (°C)'],
 ['h_dry','Khô dưới (%)'],['h_humid','Ẩm từ (%)'],['h_danger','Nguy hiểm từ (%)'],['light_low_pct','Tối dưới (%)'],['light_high_pct','Chói trên (%)'],
 ['dist_margin_cm','Biên hiện diện (cm)'],['dist_fixed_cm','Ngưỡng cố định (cm)'],['idle_min','Vắng lâu sau (phút)']];
$('fields').innerHTML=F.map(f=>`<label>${f[1]}<input type="number" step="any" id="f_${f[0]}"></label>`).join('');
const say=t=>{$('msg').innerText=t};
const cls=l=>['normal','ok','good'].includes(l)?'ok':(l==='danger'||l==='poor'?'bad':'warn');
async function post(url,body,json){
  const r=await fetch(url,{method:'POST',body:json?JSON.stringify(json):body});
  const t=await r.text(); say((r.ok?'✔ ':'✖ ')+t.slice(0,160)); return r.ok;
}
async function loadCfg(){
  const c=await (await fetch('/api/config')).json();
  F.forEach(f=>{$('f_'+f[0]).value=c[f[0]]});
  $('alerts').checked=c.alerts_enabled;
  $('dbase').innerText=c.dist_base_cm; $('ldark').innerText=c.light_dark_adc; $('lbright').innerText=c.light_bright_adc;
  const un=c.light_dark_adc===0&&c.light_bright_adc===4095, half=!un&&(c.light_dark_adc===0||c.light_bright_adc===4095);
  $('lcal').innerText=un?'(chưa hiệu chỉnh: ánh sáng = ADC/4095)':half?'(⚠ mới đặt một mức: hãy đặt nốt mức còn lại hoặc bấm Đặt lại)':'(đã hiệu chỉnh đủ hai mức)';
}
async function saveCfg(){const o={};F.forEach(f=>{o[f[0]]=parseFloat($('f_'+f[0]).value)}); o.idle_min=Math.round(o.idle_min);
  if(await post('/api/config',null,o)) loadCfg();}
let autoModeRevision=0;
$('auto').onchange=async()=>{
  const control=$('auto');
  const message=$('automsg');
  const requested=control.checked;
  control.disabled=true;
  autoModeRevision++;
  message.textContent='Đang cập nhật chế độ tự động…';
  let saved=false;
  try {
    const r=await fetch('/api/config',{method:'POST',body:JSON.stringify({auto_mode:requested})});
    saved=r.ok;
  } catch(e) {}
  const revision=++autoModeRevision;
  control.disabled=false;
  await poll(true);
  if(revision===autoModeRevision)message.textContent=saved?'':'Không cập nhật được chế độ tự động.';
};
$('alerts').onchange=async()=>{await post('/api/config',null,{alerts_enabled:$('alerts').checked}); loadCfg();};
async function cal(w){ if(await post('/api/calibrate?what='+w)) loadCfg(); }
let ledSending=false;
async function led(i){
  if(ledSending)return;
  ledSending=true;
  $('b1').disabled=$('b2').disabled=true;
  $('ledmsg').textContent='Đang gửi lệnh LED'+i+'…';
  try {
    const r=await fetch('/toggle?led='+i,{method:'POST'});
    $('ledmsg').textContent=r.ok
      ? (i===2?'Đã gửi yêu cầu LED2.':'Đã cập nhật LED1.')
      : 'Không điều khiển được LED'+i+'. Kiểm tra chế độ tự động và kết nối node.';
  } catch(e) {
    $('ledmsg').textContent='Mất kết nối với gateway.';
  } finally {
    ledSending=false;
    await poll(true);
  }
}
async function upload(which){
  const f=$(which==='gw'?'fwgw':'fwnode').files[0]; if(!f){say('Chọn file .bin trước');return;}
  if(!confirm('Nạp '+f.name+' ('+f.size+' byte)?'))return;
  const fd=new FormData(); fd.append('fw',f,f.name);
  say('Đang tải lên... '+(which==='node'?'(mất 1-2 phút, node sẽ khởi động lại)':''));
  try{const r=await fetch(which==='gw'?'/update':'/update_node?size='+f.size,{method:'POST',body:fd}); say((r.ok?'✔ ':'✖ ')+await r.text());}
  catch(e){say(which==='gw'?'Gateway đang khởi động lại, tải lại trang sau vài giây':'Lỗi: '+e);}
}
let pollRequest=null;
function poll(fresh=false){
  if(pollRequest)return fresh?pollRequest.then(()=>poll()):pollRequest;
  pollRequest=readDashboard().finally(()=>{pollRequest=null;});
  return pollRequest;
}
async function readDashboard(){
  const revision=autoModeRevision;
  try{
    const d=await (await fetch('/sensors',{cache:'no-store'})).json();
    $('temp').innerText=d.temp; $('hum').innerText=d.hum; $('light').innerText=d.light; $('lpct').innerText=d.light_pct;
    $('dist').innerText=d.dist; $('room').innerText=d.room; $('env').innerText=d.env; $('ai').innerText=d.ai;
    $('cloud').innerText=d.cloud?'online':'offline';
    $('tl').innerText=d.temp_level; $('tl').className='pill '+cls(d.temp_level);
    $('hl').innerText=d.hum_level;  $('hl').className='pill '+cls(d.hum_level==='ok'?'ok':d.hum_level);
    $('ll').innerText=d.light_level;$('ll').className='pill '+(d.light_level==='ok'?'ok':'warn');
    $('node').innerText=d.node_online?'online':'OFFLINE'; $('rssi').innerText=d.link_rssi||'-';
    $('loss').innerText=d.loss_pct; $('rx').innerText=d.rx; $('lost').innerText=d.lost;
    $('nfw').innerText=d.node_fw?(d.node_fw/100).toFixed(1):'-'; $('fw').innerText=d.fw; $('fw2').innerText=d.fw;
    $('l1').innerText=d.led1?'ON':'OFF';
    $('l2').innerText=d.led2_available?(d.led2?'ON':'OFF'):'–';
    const led2Pending=d.led2_available&&d.led2!==d.led2_requested;
    if(led2Pending)$('l2').innerText=d.led2_requested?'Đang bật…':'Đang tắt…';
    if(revision===autoModeRevision&&!$('auto').disabled){
      $('auto').checked=d.auto_mode;
      $('b1').disabled=ledSending||d.auto_mode;
      $('b2').disabled=ledSending||d.auto_mode||!d.led2_available;
      $('ledhint').innerText=d.auto_mode?'(đang ở chế độ tự động)':'';
    }
  }catch(e){}
}
loadCfg(); poll(); setInterval(poll,1000);
</script></body></html>)rawliteral";

static const char SETTINGS_PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="vi"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Wi-Fi Settings</title>
<style>
  body{font-family:"Segoe UI",Arial,sans-serif;background:#f2f3f5;color:#333;margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center}
  .container{background:linear-gradient(135deg,#1e90ff,#00bfff);padding:30px 40px;border-radius:20px;box-shadow:0 4px 25px rgba(0,0,0,.15);width:90%;max-width:400px;color:#f2f3f5;text-align:center}
  input{width:100%;padding:10px;border:none;border-radius:10px;font-size:1em;box-sizing:border-box;margin-bottom:12px}
  button{margin-top:8px;background:#00ffcc;color:#000;font-weight:bold;border:none;border-radius:25px;padding:10px 20px;cursor:pointer;font-size:1em}
  #back{background:#f2f3f5;color:#007bff}
  .st{font-size:1.35em;font-weight:bold;margin:10px 0}
  .row{margin:6px 0;font-size:1.05em;word-break:break-all} .row b{background:rgba(255,255,255,.25);padding:2px 8px;border-radius:8px}
  a{color:#fff;font-weight:bold}
</style></head><body><div class="container">
<h1>⚙️ Cấu hình Wi-Fi</h1>
<form id="wifiForm">
 <input id="ssid" type="text" placeholder="Tên Wi-Fi (SSID)" required>
 <input id="pass" type="password" placeholder="Mật khẩu (bỏ trống nếu không có)">
 <button type="submit">Kết nối</button>
 <button type="button" id="back" onclick="window.location='/'">Quay lại</button>
</form><p id="msg"></p>
<p style="font-size:.8em">Chỉ Wi-Fi <b>2.4 GHz</b>, WPA2 thường (không dùng được mạng 5 GHz, WPA2-Enterprise, hoặc mạng bắt đăng nhập qua trình duyệt). Giữ nút BOOT 3 giây để xóa Wi-Fi đã lưu.</p>
</div><script>
const box=document.getElementById('msg');
let miss=0, started=false;
function esc(t){return String(t).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));}
function show(cls,title,body){box.innerHTML='<div class="st '+cls+'">'+title+'</div>'+(body||'');}
function poll(){
  fetch('/wifi_status',{cache:'no-store'}).then(r=>r.json()).then(s=>{
    miss=0;
    if(s.state==='connected')
      show('','✅ Kết nối thành công','<div class="row">STA IP address: <b>'+esc(s.ip)+'</b></div>'
        +'<div class="row"><a href="http://smartclassroom.local/">http://smartclassroom.local/</a></div>'
        +'<small>Nối máy vào cùng mạng router rồi mở link trên. Wi-Fi của gateway sẽ tắt sau ít giây.</small>');
    else if(s.state==='failed') show('','❌ Kết nối thất bại','<div class="row">'+esc(s.reason)+'</div>');
    else if(s.state==='connecting'||started){ show('','⏳ Đang kết nối...'); setTimeout(poll,1000); }
  }).catch(()=>{
    miss++;
    if(miss<25){ show('','⏳ Đang kết nối...'); setTimeout(poll,1500); }
    else show('','⚠️ Không còn liên lạc với gateway','<small>Nếu Wi-Fi của gateway đã tắt thì có thể đã kết nối router: nối máy vào mạng router, mở http://smartclassroom.local/ hoặc xem IP trên Serial Monitor.</small>');
  });
}
document.getElementById('wifiForm').onsubmit=function(e){
  e.preventDefault();
  started=true; miss=0; show('','⏳ Đang kết nối...');
  const b=new URLSearchParams({ssid:document.getElementById('ssid').value,pass:document.getElementById('pass').value});
  fetch('/connect',{method:'POST',body:b}).then(()=>setTimeout(poll,1000)).catch(()=>setTimeout(poll,1000));
};
poll();   // opening the page later still shows the last result
</script></body></html>)rawliteral";

// ---------------------------------------------------------------- helpers
static bool authOk()
{
  if (strlen(WEB_PASS) == 0) return true;
  return server.authenticate(WEB_USER, WEB_PASS);
}
static bool requireAuth()
{
  if (authOk()) return true;
  server.requestAuthentication();
  return false;
}

bool led2Available()
{
  return nodeOnline() && (g_nodeFlags & FLAG_LED2) != 0;
}

bool getLedStatus(int id)
{
  if (id == 1) return led1_state.load();
  return id == 2 && led2Available() && (g_nodeFlags & FLAG_LED2_ON) != 0;
}

bool setLedManual(int id, bool on)
{
  if (cfgGet().auto_mode) return false;
  if (id == 1) { led1_state = on; digitalWrite(LED1_PIN, on ? HIGH : LOW); return true; }
  if (id == 2 && led2Available() && !g_nodeOtaBusy) { led2Requested.store(on); return true; }
  return false;
}

// Auto mode: the LEDs show the classroom state instead of being decoration.
static void updateLeds()
{
  if (cfgGet().auto_mode) {
    SnapshotShared s = getSharedSnapshot();
    const bool on = s.env == "attention" || s.env == "poor";
    led1_state.store(on);
    digitalWrite(LED1_PIN, on ? HIGH : LOW);
    led2Requested.store(s.room == "active" || s.room == "unstable");
  }

  static bool sent = false;
  static bool lastSent = false;
  if (!led2Available() || g_nodeOtaBusy) {
    sent = false;
    return;
  }

  const bool wanted = led2Requested.load();
  // Send changes even if a stale sample already reports the requested state.
  // Retry while the node's samples have yet to confirm it.
  if (!sent || lastSent != wanted || getLedStatus(2) != wanted) {
    sent = nodeSendCmd(CMD_SET_LED2, wanted ? 1 : 0);
    lastSent = wanted;
  }
}

static void loadWifi()
{
  Preferences p; p.begin("wifi", true);
  wifi_ssid = p.getString("ssid", ""); wifi_password = p.getString("pass", "");
  p.end();
}
static void saveWifi()
{
  Preferences p; p.begin("wifi", false);
  p.putString("ssid", wifi_ssid); p.putString("pass", wifi_password);
  p.end();
}
static void clearWifi()
{
  Preferences p; p.begin("wifi", false); p.clear(); p.end();
  wifi_ssid = ""; wifi_password = "";
  Serial.println("[WIFI] saved credentials erased");
}

// ---------------------------------------------------------------- handlers
void handleRoot()     { if (!requireAuth()) return; server.send_P(200, "text/html", MAIN_PAGE); }
void handleSettings() { if (!requireAuth()) return; server.send_P(200, "text/html", SETTINGS_PAGE); }

void handleToggle()
{
  if (!requireAuth()) return;
  int led = server.arg("led").toInt();
  bool cur = (led == 1) ? led1_state.load() : led2Requested.load();
  if (!setLedManual(led, !cur)) { server.send(409, "text/plain", "LED unavailable, in auto mode, or invalid ID"); return; }
  server.send(200, "application/json",
              "{\"led1\":\"" + String(getLedStatus(1) ? "ON" : "OFF") + "\",\"led2\":\"" + String(getLedStatus(2) ? "ON" : "OFF") + "\"}");
}

void handleSensors()
{
  float t = 0, h = 0, l = -1, d = -1;
  getAverage4(&t, &h, &l, &d);                         // 10-sample average computed on the ESP32
  Config c = cfgGet();
  SnapshotShared s = getSharedSnapshot();
  uint32_t total = g_rxCount + g_lostCount;
  uint32_t age = g_lastRxMs ? (millis() - g_lastRxMs) / 1000 : 0;

  JsonDocument j;
  j["temp"] = serialized(String(t, 2)); j["hum"] = serialized(String(h, 2));
  j["light"] = serialized(String(l, 0)); j["light_pct"] = serialized(String(lightPct(l, c), 0));
  j["dist"] = serialized(String(d, 1));
  j["temp_level"] = tempLevelNow(); j["hum_level"] = humLevelNow(); j["light_level"] = lightLevelNow();
  j["room"] = s.room; j["env"] = s.env; j["ai"] = s.ai; j["cloud"] = s.cloud ? 1 : 0;
  j["node_online"] = s.nodeOnline; j["node_age_s"] = age;
  j["link_rssi"] = (int)g_linkRssi; j["rx"] = g_rxCount; j["lost"] = g_lostCount;
  j["loss_pct"] = serialized(String(total ? 100.0f * g_lostCount / total : 0.0f, 1));
  j["node_fw"] = g_nodeFw; j["fw"] = FW_VERSION;
  j["led1"] = getLedStatus(1); j["led2"] = getLedStatus(2);
  j["led2_available"] = led2Available();
  j["led2_requested"] = led2Requested.load();
  j["auto_mode"] = (bool)c.auto_mode; j["alerts_enabled"] = (bool)c.alerts_enabled;
  String out; serializeJson(j, out);
  server.sendHeader("Access-Control-Allow-Origin", "*");   // lets the N06 dashboard (PC) fetch it
  server.send(200, "application/json", out);
}

void handleEvents()
{
  server.sendHeader("Access-Control-Allow-Origin", "*");   // N06 dashboard
  server.send(200, "application/json", eventsJson());
}

void handleConfigGet()
{
  JsonDocument j; cfgToJson(cfgGet(), j.to<JsonObject>());
  String out; serializeJson(j, out);
  server.send(200, "application/json", out);
}

void handleConfigPost()
{
  if (!requireAuth()) return;
  JsonDocument j;
  if (deserializeJson(j, server.arg("plain"))) { server.send(400, "text/plain", "bad JSON"); return; }
  int n = cfgApply(j.as<JsonObjectConst>());
  if (n < 0) { server.send(400, "text/plain", "rejected: out of range or inconsistent (e.g. caution >= warning)"); return; }
  server.send(200, "text/plain", String(n) + " value(s) saved");
}

void handleCalibrate()
{
  if (!requireAuth()) return;
  String w = server.arg("what");
  bool ok = (w == "dark") ? cfgCalibLight(false) : (w == "bright") ? cfgCalibLight(true) : (w == "distance") ? cfgCalibDistance() : (w == "reset_light") ? cfgResetLightCalib() : false;
  server.send(ok ? 200 : 409, "text/plain", ok ? "calibrated from the current 10-sample average" : "no valid reading yet (is the sensor wired and the node online?)");
}

void handleConnect()
{
  if (!requireAuth()) return;
  if (server.arg("ssid").isEmpty()) { server.send(400, "text/plain", "Chưa nhập tên Wi-Fi"); return; }
  wifi_ssid = server.arg("ssid");
  wifi_password = server.arg("pass");
  connecting = true;                       // set before answering: the page polls /wifi_status right away
  connect_start_ms = millis();
  s_wifiFail = "";
  s_apOffAt = 0;
  server.send(200, "text/plain", "ok");
  connectToWiFi();                         // isAPMode is still true here -> AP+STA, the access point stays up
}

void handleWifiStatus()
{
  if (!requireAuth()) return;
  const char *state = connecting ? "connecting" : (WiFi.status() == WL_CONNECTED && !isAPMode) ? "connected"
                      : s_wifiFail.length() ? "failed" : "ap";
  JsonDocument d;
  d["state"] = state;
  d["reason"] = s_wifiFail;
  d["ip"] = WiFi.localIP().toString();
  d["ssid"] = wifi_ssid;
  String out; serializeJson(d, out);
  server.send(200, "application/json", out);
}

// ---- gateway firmware upload (local OTA) ----
static bool s_updOk = false;
static void onUpdateUpload()
{
  if (!authOk()) return;
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    s_updOk = Update.begin(UPDATE_SIZE_UNKNOWN);
    if (!s_updOk) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_updOk && Update.write(up.buf, up.currentSize) != up.currentSize) { s_updOk = false; Update.abort(); }
  } else if (up.status == UPLOAD_FILE_END) {
    if (s_updOk) s_updOk = Update.end(true);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort(); s_updOk = false;
  }
}
static void onUpdateDone()
{
  if (!requireAuth()) return;
  server.send(s_updOk ? 200 : 500, "text/plain", s_updOk ? "OK, gateway is rebooting into the new firmware" : "FAILED, old firmware kept");
  if (s_updOk) { otaGuardArm(); delay(500); ESP.restart(); }
}

// ---- sensor-node firmware relay (OTA over ESP-NOW) ----
static bool s_nodeOk = false;
static uint32_t s_nodeSize = 0;
static void onNodeUpload()
{
  if (!authOk()) return;
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    s_nodeSize = server.arg("size").toInt();
    s_nodeOk = s_nodeSize > 0 && nodeKnown() && nodeOtaBegin(s_nodeSize);
    Serial.printf("[OTA] node relay %s (%lu bytes)\n", s_nodeOk ? "started" : "could not start", (unsigned long)s_nodeSize);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_nodeOk) s_nodeOk = nodeOtaWrite(up.buf, up.currentSize);
  } else if (up.status == UPLOAD_FILE_END) {
    if (s_nodeOk) s_nodeOk = (up.totalSize == s_nodeSize) && nodeOtaEnd();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    s_nodeOk = false; g_nodeOtaBusy = false;
  }
}
static void onNodeDone()
{
  if (!requireAuth()) return;
  server.send(s_nodeOk ? 200 : 500, "text/plain",
              s_nodeOk ? "OK, node verified the image and is rebooting (back online in ~10 s)" : "FAILED, node keeps its old firmware (is it online and paired?)");
}

// ========== WiFi ==========
void setupServer()
{
  server.on("/", HTTP_GET, handleRoot);
  server.on("/settings", HTTP_GET, handleSettings);
  server.on("/sensors", HTTP_GET, handleSensors);
  server.on("/events", HTTP_GET, handleEvents);
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/calibrate", HTTP_POST, handleCalibrate);
  server.on("/toggle", HTTP_POST, handleToggle);
  server.on("/connect", HTTP_POST, handleConnect);
  server.on("/wifi_status", HTTP_GET, handleWifiStatus);
  server.on("/update", HTTP_POST, onUpdateDone, onUpdateUpload);
  server.on("/update_node", HTTP_POST, onNodeDone, onNodeUpload);
  server.begin();
}

void startAP()
{
  bool apWasUp = (WiFi.getMode() == WIFI_AP_STA);   // after a failed attempt: just drop the STA side, keep clients
  s_apOffAt = 0;
  WiFi.mode(WIFI_AP);
  if (!apWasUp && !WiFi.softAP(ssid.c_str(), password.c_str()))
    Serial.println("softAP failed (password >= 8?)");
  Serial.print("AP IP address: ");
  Serial.println(WiFi.softAPIP());
  isAPMode = true;
  connecting = false;
  isWifiConnected = false;
  espnowReinit();                          // ESP-NOW must be re-initialised after a Wi-Fi mode change
}

void connectToWiFi()
{
  static bool eventsOn = false;
  if (!eventsOn) { WiFi.onEvent(onWifiEvent); eventsOn = true; }
  s_discReason = 0;
  WiFi.persistent(false);                  // credentials are kept by saveWifi(), not by the Wi-Fi driver
  WiFi.mode(isAPMode ? WIFI_AP_STA : WIFI_STA);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);          // several routers with the same name: take the strongest
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setAutoReconnect(true);
  if (wifi_password.isEmpty())
  {
    WiFi.begin(wifi_ssid.c_str());
  }
  else
  {
    WiFi.begin(wifi_ssid.c_str(), wifi_password.c_str());
  }
  Serial.print("Connecting to: ");
  Serial.println(wifi_ssid);               // never print the password
}

// ========== Main task ==========
void main_server_task(void *pvParameters)
{
  pinMode(BOOT_PIN, INPUT_PULLUP);
  pinMode(LED1_PIN, OUTPUT);

  loadWifi();
  if (wifi_ssid.length()) {                // power-cycle: go straight back to the router, no manual setup
    Serial.println("[WIFI] saved credentials found, connecting");
    isAPMode = false; connecting = true; connect_start_ms = millis();
    connectToWiFi();
  } else {
    startAP();
  }
  setupServer();                           // only once: the server keeps listening across mode changes

  uint32_t bootDown = 0, lastLed = 0;
  bool bootCleared = false;

  while (1)
  {
    server.handleClient();

    if (millis() - lastLed > 500) { lastLed = millis(); updateLeds(); }

    // BOOT button: press = back to AP mode; hold 3 s = also forget the saved Wi-Fi
    if (digitalRead(BOOT_PIN) == LOW)
    {
      if (bootDown == 0) {
        bootDown = millis();
        bootCleared = false;
        if (!isAPMode) startAP();
      } else if (!bootCleared && millis() - bootDown >= 3000) {
        clearWifi();
        bootCleared = true;
      }
    }
    else bootDown = 0;

    // access point goes away a few seconds after the router connection was reported to the setup page
    if (s_apOffAt && (int32_t)(millis() - s_apOffAt) >= 0)
    {
      s_apOffAt = 0;
      if (WiFi.getMode() == WIFI_AP_STA && WiFi.status() == WL_CONNECTED)
      {
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
        MDNS.end(); MDNS.begin("smartclassroom");
        espnowReinit();
        Serial.println("[WIFI] access point switched off, STA only");
      }
    }

    // STA Mode
    if (connecting)
    {
      if (WiFi.status() == WL_CONNECTED)
      {
        Serial.print("STA IP address: ");
        Serial.println(WiFi.localIP());
        s_wifiFail = "";
        if (MDNS.begin("smartclassroom")) Serial.println("[WIFI] also reachable at http://smartclassroom.local/");
        if (WiFi.getMode() == WIFI_AP_STA) s_apOffAt = millis() + AP_GRACE_MS;
        saveWifi();                         // only credentials that really worked are stored
        isWifiConnected = true; // Internet access

        xSemaphoreGive(xBinarySemaphoreInternet);

        isAPMode = false;
        connecting = false;
        espnowReinit();
      }
      else if (millis() - connect_start_ms > WIFI_CONNECT_TIMEOUT_MS)
      {
        s_wifiFail = discReasonText(s_discReason);
        Serial.printf("WiFi connect failed (reason %u: %s). Back to AP.\n", (unsigned)s_discReason, s_wifiFail.c_str());
        startAP();
        connecting = false;
        isWifiConnected = false;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(20)); // avoid watchdog reset
  }
}
