'use strict';
const $=id=>document.getElementById(id),MAX_POINTS=60;
let entries=[],currentIdentity=null,timer=null,polling=false;
function numeric(v){
  if((typeof v!=='number'&&typeof v!=='string')||String(v).trim()==='')return null;
  const n=Number(v);return Number.isFinite(n)?n:null;
}
function reading(v,kind){
  const n=numeric(v);
  if(n===null)return null;
  // Negative temperatures are valid; -1 is only a sentinel for light/distance.
  if(kind==='h'||kind==='l')return n>=0&&n<=100?n:null;
  if(kind==='d')return n>=0?n:null;
  return n;
}
function flag(v){return v===true||v===1||v==='1'||v==='true'?true:v===false||v===0||v==='0'||v==='false'?false:null}
const LABELS={
  normal:'Bình thường',ok:'Ổn định',caution:'Cần chú ý',warning:'Cảnh báo',danger:'Nguy hiểm',
  dry:'Khô',humid:'Ẩm cao',dark:'Thiếu sáng',bright:'Quá sáng',
  good:'Tốt',attention:'Cần chú ý',poor:'Kém',unknown:'Chưa xác định',
  active:'Có hoạt động',empty:'Không phát hiện hiện diện',idle_long:'Không hoạt động kéo dài',
  unstable:'Hiện diện thay đổi liên tục',no_sensor:'Không có cảm biến khoảng cách',node_offline:'Node mất kết nối',
  online:'Đã kết nối',offline:'Mất kết nối','n/a':'Chưa có kết quả','no-model':'Chưa có mô hình',
  'no-sensor':'Thiếu dữ liệu cảm biến',error:'Lỗi suy luận',abnormal:'Bất thường'
};
const TYPES={temp:'Nhiệt độ',hum:'Độ ẩm',light:'Ánh sáng',room:'Trạng thái phòng',env:'Môi trường',node:'Node',ai:'AI'};
function label(v){return LABELS[v]||LABELS[String(v).toLowerCase()]||String(v??'Chưa xác định')}
function stateClass(v){
  v=String(v??'').toLowerCase();
  if(v==='abnormal')return 'danger';
  if(['danger','poor','error'].includes(v))return 'danger';
  if(['caution','warning','dry','humid','dark','bright','attention','unstable','idle_long','offline','node_offline'].includes(v))return 'warn';
  if(['normal','ok','good','active','empty','online'].includes(v))return 'ok';
  return 'info';
}
function severity(e){
  // Classify the destination of a transition, never a substring of the old state.
  const destination=String(e.detail??'').split('>').pop().trim();
  return stateClass(destination);
}
function esc(s){return String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]))}
function fmt(v,kind,unit=''){const n=reading(v,kind);return n===null?'—':n.toLocaleString('vi-VN',{maximumFractionDigits:2})+unit}
const chart={cv:$('chart'),data:[[],[],[]],times:[]};
function drawChart(){
  const cv=chart.cv,dpr=window.devicePixelRatio||1,w=cv.clientWidth,h=cv.clientHeight;
  if(!w||!h)return;
  cv.width=w*dpr;cv.height=h*dpr;
  const g=cv.getContext('2d');g.scale(dpr,dpr);
  const css=getComputedStyle(document.body),muted=css.getPropertyValue('--muted'),line=css.getPropertyValue('--line');
  const L=45,R=12,lane=(h-25)/3,ph=lane-32;
  [['Nhiệt độ','°C','#ff9b72'],['Độ ẩm','%','#68a9ff'],['Ánh sáng','%','#f4bd62']].forEach(([label,unit,color],k)=>{
    const data=chart.data[k],valid=data.filter(Number.isFinite),top=k*lane+20;
    const lo=k===0?Math.min(0,Math.floor(Math.min(0,...valid)/10)*10):0;
    const hi=k===0?Math.max(40,Math.ceil(Math.max(0,...valid)/10)*10):100;
    const y=v=>top+ph*(1-(v-lo)/(hi-lo));
    const first=chart.times[0],last=chart.times[chart.times.length-1];
    const x=i=>L+(w-L-R)*(last>first?(chart.times[i]-first)/(last-first):1);
    g.font='11px system-ui';g.fillStyle=color;g.textAlign='left';
    g.fillText(label+' ('+unit+')',L,k*lane+12);
    const v=data[data.length-1];g.textAlign='right';
    g.fillText(Number.isFinite(v)?v.toLocaleString('vi-VN',{maximumFractionDigits:2})+' '+unit:'Chưa có mẫu mới',w-R,k*lane+12);
    [lo,(lo+hi)/2,hi].forEach(v=>{
      g.strokeStyle=line;g.beginPath();g.moveTo(L,y(v));g.lineTo(w-R,y(v));g.stroke();
      g.fillStyle=muted;g.fillText(String(v),L-8,y(v)+4);
    });
    g.strokeStyle=color;g.lineWidth=2;g.beginPath();let started=false;
    data.forEach((v,i)=>{
      if(!Number.isFinite(v)){started=false;return}
      if(!started){g.moveTo(x(i),y(v));started=true}else g.lineTo(x(i),y(v));
    });g.stroke();
    data.forEach((v,i)=>{
      if(Number.isFinite(v)&&(i===data.length-1||(!Number.isFinite(data[i-1])&&!Number.isFinite(data[i+1])))){
        g.fillStyle=color;g.beginPath();g.arc(x(i),y(v),3,0,Math.PI*2);g.fill();
      }
    });
    if(!valid.length){g.fillStyle=muted;g.textAlign='center';g.fillText('Đang chờ dữ liệu',(L+w-R)/2,top+ph/2)}
  });
  if(chart.times.length){
    g.fillStyle=muted;g.textAlign='left';g.fillText(new Date(chart.times[0]).toLocaleTimeString('vi-VN'),L,h-3);
    g.textAlign='right';g.fillText(new Date(chart.times[chart.times.length-1]).toLocaleTimeString('vi-VN'),w-R,h-3);
  }
}

function setState(id,text,state='info'){const el=$(id);el.textContent=text;el.className='state-'+state}
function invalidate(reason){
  ['t','h','l','d'].forEach(id=>$(id).textContent='—');
  ['tl','hl','ll','room','env','ai','cloud','node','health-value'].forEach(id=>setState(id,'Chưa xác định'));
  $('env-icon').textContent='?';$('env-icon').className='big-icon state-info';
  $('health-copy').textContent=reason;
}
function timeText(ts){return Number.isFinite(Number(ts))&&ts!==null?new Date(Number(ts)).toLocaleString('vi-VN'):'Chưa có'}
function paintCurrent(snapshot){
  const live=snapshot.current,d=live?.values||{},fresh=live?.fresh===true&&!snapshot.error,online=fresh&&live.node_online===true;
  $('connection-dot').classList.toggle('online',!snapshot.error);
  $('connection-label').textContent=snapshot.error?'Lỗi kết nối CoreIOT':'CoreIOT API đã kết nối';
  $('side-state').textContent=currentIdentity.name;
  $('side-copy').textContent=fresh?'Đã nhận telemetry mới':'Đang chờ telemetry mới từ gateway';
  $('last-update').textContent='Telemetry: '+timeText(live?.ts??null)+(fresh?'':' · chưa có / đã cũ');
  $('offline').style.display=online?'none':'block';
  $('offline').textContent=snapshot.error||(!fresh?'Telemetry quá 45 giây hoặc chưa có timestamp hợp lệ — không dùng số liệu cũ như dữ liệu hiện tại.':live.node_online===false?'Node cảm biến offline.':'Telemetry chưa xác nhận node online.');
  const fields=[['t','temperature','t'],['h','humidity','h'],['l','light_pct','l'],['d','distance','d']];
  for(const [id,key,kind] of fields)$(id).textContent=online?fmt(d[key],kind):'—';
  for(const [id,key,value,kind] of [['tl','temp_level','temperature','t'],['hl','hum_level','humidity','h'],['ll','light_level','light_pct','l']]){
    const valid=online&&reading(d[value],kind)!==null;
    setState(id,valid?label(d[key]):'Chưa có dữ liệu mới',valid?stateClass(d[key]):'info');
  }
  setState('node',!fresh||live.node_online===null?'Chưa xác định':online?'Online':'Offline',!fresh?'info':online?'ok':'warn');
  setState('cloud',fresh?'Có dữ liệu mới':'Chưa có dữ liệu mới',fresh?'ok':'info');
  for(const key of ['room','env','ai'])setState(key,online?label(d[key]):'Chưa xác định',online?stateClass(d[key]):'info');
  const env=online?d.env:'unknown',state=stateClass(env);
  setState('health-value',label(env),state);
  $('env-icon').textContent=state==='ok'?'✓':['warn','danger'].includes(state)?'!':'?';$('env-icon').className='big-icon state-'+state;
  $('health-copy').textContent=online?'Đánh giá môi trường do board gửi qua CoreIOT.':'Chưa có telemetry mới để đánh giá môi trường.';
}
function paintChart(history){
  const keys=['temperature','humidity','light_pct'],maps=keys.map(k=>new Map((history?.[k]||[]).map(p=>[Number(p.ts),p.value])));
  const node=new Map((history?.node_online||[]).map(p=>[Number(p.ts),p.value]));
  const times=[...new Set([...node.keys(),...maps.flatMap(m=>[...m.keys()])])].sort((a,b)=>a-b).slice(-MAX_POINTS);
  chart.times=[];chart.data=[[],[],[]];let previous=null;
  for(const ts of times){
    if(previous!==null&&ts-previous>45000){chart.times.push(previous+1);chart.data.forEach(data=>data.push(null))}
    chart.times.push(ts);
    maps.forEach((m,i)=>chart.data[i].push(flag(node.get(ts))===true?reading(m.get(ts),['t','h','l'][i]):null));
    previous=ts;
  }
  chart.times=chart.times.slice(-MAX_POINTS);chart.data=chart.data.map(d=>d.slice(-MAX_POINTS));drawChart();
}
const CONFIG_NAMES={
  t_cold:'Nhiệt độ thấp (°C)',t_caution:'Nhiệt độ cần chú ý (°C)',t_warning:'Nhiệt độ cảnh báo (°C)',t_danger:'Nhiệt độ nguy hiểm (°C)',
  h_dry:'Ngưỡng khô (%)',h_humid:'Ngưỡng ẩm cao (%)',h_danger:'Độ ẩm nguy hiểm (%)',
  light_low_pct:'Ngưỡng thiếu sáng (%)',light_high_pct:'Ngưỡng quá sáng (%)',light_dark_adc:'ADC hiệu chỉnh tối',light_bright_adc:'ADC hiệu chỉnh sáng',
  dist_base_cm:'Khoảng cách nền (cm)',dist_margin_cm:'Biên khoảng cách (cm)',dist_fixed_cm:'Ngưỡng khoảng cách cố định (cm)',
  idle_min:'Thời gian không hoạt động (phút)',alerts_enabled:'Cho phép cảnh báo',auto_mode:'Chế độ tự động'
};
function paintConfig(rows,error){
  $('config-status').textContent=error||(rows?rows.some(r=>r.state==='pending')?'Có cấu hình yêu cầu khác với giá trị board báo gần nhất.':rows.some(r=>r.state==='unknown')?'Một số thông số chưa được board xác nhận.':'Đã đọc cấu hình board báo gần nhất; đối chiếu chi tiết bên dưới.':'Chưa đọc được cấu hình.');
  const cell=(value,key)=>value?esc(['alerts_enabled','auto_mode'].includes(key)?flag(value.value)===true?'Bật':flag(value.value)===false?'Tắt':'Chưa rõ':value.value)+'<small class="config-time">'+esc(timeText(value.ts))+'</small>':'—';
  const states={synced:['Khớp báo cáo gần nhất','ok'],pending:['Chờ đồng bộ / khác giá trị','warn'],unknown:['Chưa có xác nhận board','info'],reported:['Board đã báo; chưa có yêu cầu','info']};
  $('config-body').innerHTML=rows?rows.map(r=>'<tr><td>'+esc(CONFIG_NAMES[r.key]||r.key)+'</td><td>'+cell(r.effective,r.key)+'</td><td>'+cell(r.desired,r.key)+'</td><td class="state-'+states[r.state][1]+'">'+states[r.state][0]+'</td></tr>').join(''):'<tr><td colspan="4" class="empty">Chưa có cấu hình. Không dùng ngưỡng giả định.</td></tr>';
}
const EVENT_NAMES={temp_level:'Nhiệt độ',hum_level:'Độ ẩm',light_level:'Ánh sáng',room:'Trạng thái phòng',env:'Môi trường',node_online:'Node',ai:'AI'};
function eventSeverity(e){return stateClass(e.to)}
function renderEvents(){
  const q=$('search').value.trim().toLowerCase(),filter=$('filter').value;
  const matches=entries.filter(e=>{
    const s=eventSeverity(e);
    return (filter==='all'||(filter==='danger'?['danger','warn'].includes(s):s===filter))&&
      (!q||[e.gateway,e.deviceId,e.type,EVENT_NAMES[e.type],label(e.from),label(e.to)].join(' ').toLowerCase().includes(q));
  }),rows=matches.slice(0,50);
  $('event-count').textContent=entries.length;
  $('event-summary').textContent='Hiển thị '+rows.length+' / '+matches.length+' sự kiện phù hợp · Đã tải '+entries.length+' sự kiện của gateway đang chọn.';
  $('events-body').innerHTML=rows.length?rows.map(e=>{
    const d=e.values||{},detail=e.from===null?'Ghi nhận ban đầu: '+label(e.to):label(e.from)+' → '+label(e.to);
    return '<tr><td>'+esc(timeText(e.ts))+'</td><td title="'+esc(e.deviceId)+'">'+esc(e.gateway)+'</td><td><span class="event-type"><i class="'+eventSeverity(e)+'"></i>'+esc(EVENT_NAMES[e.type]||e.type)+'</span></td><td>'+esc(detail)+'</td><td>'+fmt(d.temperature,'t',' °C')+'</td><td>'+fmt(d.humidity,'h',' %')+'</td><td>'+fmt(d.light_pct,'l',' %')+'</td><td>'+fmt(d.distance,'d',' cm')+'</td></tr>';
  }).join(''):'<tr><td colspan="8" class="empty">Chưa có sự kiện phù hợp của thiết bị này.</td></tr>';
}
function paint(snapshot){
  if(!snapshot.connected){
    invalidate('Chưa có phiên CoreIOT từ server. Kiểm tra terminal chạy dashboard.');
    $('connection-dot').classList.remove('online');$('connection-label').textContent='Chờ dữ liệu từ server';
    $('side-state').textContent='Chờ dữ liệu';$('side-copy').textContent='Kiểm tra trạng thái trong terminal.';
    $('status').textContent='Server chưa kết nối CoreIOT. Kiểm tra file cấu hình và terminal.';
    $('gateway-name').textContent='—';$('gateway-id').textContent='—';$('last-update').textContent='Chưa có dữ liệu';
    entries=[];renderEvents();chart.times=[];chart.data=[[],[],[]];drawChart();paintConfig(null,null);return;
  }
  currentIdentity=snapshot.identity;
  $('gateway-name').textContent=currentIdentity.name;$('gateway-id').textContent=currentIdentity.deviceId;
  entries=snapshot.events||[];paintCurrent(snapshot);paintChart(snapshot.history);paintConfig(snapshot.configuration,snapshot.configError);renderEvents();
  $('status').textContent=snapshot.error||'Đã đọc CoreIOT lúc '+timeText(snapshot.syncAt);
  $('storage-status').textContent=snapshot.historyError?'Lỗi đồng bộ/lưu nhật ký: '+snapshot.historyError:'Nhật ký được lưu tại server dashboard; đóng tab không dừng giám sát.';
}
async function api(route){
  const r=await fetch(route,{cache:'no-store',signal:AbortSignal.timeout(15000)});
  let data;try{data=await r.json()}catch(e){throw Error('Hãy chạy python dashboard/server.py và mở http://127.0.0.1:8080.')}
  if(!r.ok)throw Error(data.error||'HTTP '+r.status);
  return data;
}
async function poll(){
  if(polling)return;
  polling=true;
  try{paint(await api('/api/snapshot'))}
  catch(e){
    invalidate('Không nhận được dữ liệu mới từ server dashboard.');
    $('connection-dot').classList.remove('online');$('connection-label').textContent='Mất kết nối server';
    $('status').textContent=e.message;$('offline').style.display='block';$('offline').textContent='Không nhận được dữ liệu mới từ server dashboard.';
  }finally{polling=false;timer=setTimeout(poll,5000)}
}
function csvCell(value){
  let s=String(value??'');if(/^[=+@\t\r]/.test(s)||/^-[^0-9]/.test(s))s="'"+s;
  return '"'+s.replace(/"/g,'""')+'"';
}
function exportCSV(){
  const rows=[['telemetry_timestamp_utc','gateway_name','device_id','coreiot_host','event_id','type','from','to','detection_source','temperature_c','humidity_pct','light_pct','distance_cm'],...entries.map(e=>[new Date(e.ts).toISOString(),e.gateway,e.deviceId,e.host,e.id,e.type,e.from,e.to,e.origin,e.values.temperature,e.values.humidity,e.values.light_pct,e.values.distance])];
  const url=URL.createObjectURL(new Blob(['\uFEFF'+rows.map(r=>r.map(csvCell).join(',')).join('\r\n')],{type:'text/csv;charset=utf-8'}));
  const a=document.createElement('a');a.href=url;a.download='smartclass-coreiot-events.csv';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
}
$('csv').onclick=exportCSV;$('search').oninput=renderEvents;$('filter').onchange=renderEvents;
window.addEventListener('resize',drawChart);
renderEvents();drawChart();paintConfig(null,null);
if(location.protocol==='file:')$('status').textContent='Chạy python dashboard/server.py, nhập mật khẩu ở terminal rồi mở http://127.0.0.1:8080.';
else poll();

