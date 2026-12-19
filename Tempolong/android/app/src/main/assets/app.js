'use strict'
const $=id=>document.getElementById(id)
const icons={
 wave:'M2 10v4M7 6v12M12 2v20M17 7v10M22 10v4',
 pin:'M20 10c0 5-8 12-8 12S4 15 4 10a8 8 0 1 1 16 0M15 10a3 3 0 1 0-6 0 3 3 0 0 0 6 0',
 bell:'M18 9a6 6 0 0 0-12 0c0 6-3 6-3 8h18c0-2-3-2-3-8M10 20q2 3 4 0',
 home:'M3 10 12 3l9 7v10a1 1 0 0 1-1 1h-5v-7H9v7H4a1 1 0 0 1-1-1z',
 history:'M3 5v5h5M3 10a9 9 0 1 1 1 7M12 7v5l3 2',
 gear:'M20 12l2-2-2-4-3 .3-2-1.2L14 2h-4L9 5 7 6.3 4 6l-2 4 2 2-2 2 2 4 3-.3L9 19l1 3h4l1-3 2-1.3 3 .3 2-4z M15.5 12a3.5 3.5 0 1 0-7 0 3.5 3.5 0 0 0 7 0',
 siren:'M5 18v-6a7 7 0 0 1 14 0v6M3 18h18v3H3z M12 1v1M2 4l2 2M22 4l-2 2M9 13q0-3 3-4',
 tune:'M3 7h3m4 0h11M3 17h11m4 0h3M10 7a2 2 0 1 1-4 0 2 2 0 0 1 4 0M18 17a2 2 0 1 1-4 0 2 2 0 0 1 4 0',
 wifi:'M2 8q10-9 20 0M5 12q7-7 14 0M8 16q4-4 8 0M12 20h.01',
 sd:'M5 8l6-6h7a1 1 0 0 1 1 1v18H5zM10 9v2m3-5v5m3-5v5',
 right:'M9 6l6 6-6 6',down:'M12 2v13m-5-5 5 5 5-5M4 16v5h16v-5',
 close:'M6 6l12 12M18 6 6 18',shield:'M12 2l8 3v6q0 7-8 11-8-4-8-11V5zM8 12l3 3 5-6',
 power:'M12 2v10M6 6a9 9 0 1 0 12 0'
}
const icon=name=>'<svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="'+icons[name]+'"/></svg>'
document.querySelectorAll('[data-i]').forEach(e=>e.innerHTML=icon(e.dataset.i))
const text=(id,t)=>{if($(id).textContent!==t)$(id).textContent=t}
let info={}, data=null, filter='all', lastLog='', samples=[], lastSample='', prevBoot, pending, timer
const fmt=x=>Number.isFinite(x)?x.toFixed(2).replace('.',','):'—'
const kind={DETECTED:'Suara terdeteksi',TEST_ALARM:'Tes alarm lokal',ARM:'Pemantauan aktif',DISARM:'Pemantauan nonaktif',CALIBRATED:'Kalibrasi selesai',FAULT:'Gangguan sensor',BOOT:'ESP32 menyala'}
function toast(t){
 clearTimeout(timer);text('toast',t);$('toast').hidden=false
 timer=setTimeout(()=>$('toast').hidden=true,3600)
}
function sheet(title,description,button='Mengerti',yes=()=>{}){
 text('heading',title);text('description',description);text('okay',button)
 $('okay').onclick=()=>{$('sheet').close();yes()}
 $('sheet').showModal()
}
$('close').onclick=()=>$('sheet').close()
function show(page){
 for(const tab of document.querySelectorAll('[data-tab]')){
   const on=page===tab.dataset.tab
   $(tab.dataset.tab).hidden=!on;tab.classList.toggle('active',on)
 }
 window.scrollTo(0,0)
}
document.querySelectorAll('[data-tab]').forEach(t=>t.onclick=()=>show(t.dataset.tab))
$('more').onclick=()=>show('history')
function plot(){
 const now=Date.now()
 samples=samples.filter(s=>now-s.time<60000)
 const values=samples.map(s=>s.r)
 const max=Math.max(2,(data?.eta||0)*1.2,...values.map(v=>v*1.1))
 const y=v=>(91-90*v/max).toFixed(2)
 const points=samples.map(s=>[Math.min(320,Math.max(0,320-(now-s.time)*320/60000)).toFixed(1),y(s.r)])
 let svg='<defs><linearGradient id="fill" x2="0" y2="1"><stop stop-color="#16b594" stop-opacity=".32"/><stop offset="1" stop-color="#16b594" stop-opacity=".02"/></linearGradient></defs>'
 for(const h of [1,31,61,91]) svg+='<path d="M0 '+h+'h324" stroke="#e9efed" stroke-dasharray="3 3"/>'
 if(data?.eta>0)svg+='<path stroke="#ec9748" stroke-width="1.6" stroke-dasharray="5 4" d="M0 '+y(data.eta)+'h324"/>'
 if(points.length){
   const p=points[points.length-1], d='M'+points.join('L')
   svg+='<path d="'+d+'V92H'+points[0][0]+'Z" fill="url(#fill)"/><path d="'+d+'" fill="none" stroke="#088575" stroke-width="2.3" stroke-linejoin="round"/><circle cx="'+p[0]+'" cy="'+p[1]+'" r="4" fill="#077a67"/>'
 }else svg+='<text x="162" y="50" font-size="12" text-anchor="middle" fill="#607577">Belum ada data suara</text>'
 $('plot').innerHTML=svg
}
function entries(id,rows){
 const parent=$(id);parent.replaceChildren()
 if(!rows.length){
  const e=document.createElement('div');e.className='empty';e.textContent='Belum ada kejadian';parent.append(e);return
 }
 for(const item of rows){
   const e=document.createElement('div'),hit=item.type==='DETECTED',date=new Date(item.time)
   e.className='entry'+(hit||item.type==='FAULT'?' danger':'')
   e.innerHTML='<i>'+icon(hit?'wave':item.type==='TEST_ALARM'?'siren':item.type==='CALIBRATED'?'tune':'shield')+'</i><div><b></b><small></small></div><time></time>'
   e.querySelector('b').textContent=kind[item.type]||'Perangkat'
   e.querySelector('small').textContent=hit?'Rasio '+fmt(item.ratio)+' · η '+fmt(item.eta):date.toLocaleDateString('id-ID',{day:'numeric',month:'long',year:'numeric'})
   const tm=date.toLocaleTimeString('id-ID',{hour12:false})
   e.querySelector('time').textContent=hit?date.toLocaleDateString('id-ID',{day:'numeric',month:'short'})+' · '+tm:tm
   parent.append(e)
 }
}
function logs(){
 const rows=info.history||[]
 entries('recent',rows.slice(0,2))
 entries('log',rows.filter(x=>filter==='all'||(filter==='system'?x.type!=='DETECTED':x.type===filter)))
 $('export').disabled=!rows.length
}
document.querySelectorAll('[data-filter]').forEach(b=>b.onclick=()=>{
 filter=b.dataset.filter
 document.querySelectorAll('[data-filter]').forEach(x=>x.classList.toggle('selected',x===b))
 logs()
})
$('export').onclick=()=>Phone.exportLog()
const ready=()=>data?.state==='READY'
const armed=()=>!!data?.armed
const calibrating=()=>['SETTLING','CALIBRATING'].includes(data?.state)
function request(action){
 if(!data||pending)return
 pending={action,end:Date.now()+6000,id:info.history?.[0]?.id}
 Phone.command(action);paint()
}
function paint(){
 const live=!!data, cal=calibrating(), active=armed()
 const hero=document.querySelector('.hero')
 hero.classList.toggle('online',live);hero.classList.toggle('alert',!!data?.alarm||data?.state==='FAULT')
 text('roomName',info.config?.room||'Kamar utama')
 text('state',!live?(info.running?'Menyambung':'Belum terhubung'):data.alarm?'Alarm aktif':cal?'Kalibrasi':!ready()?'Gangguan':active?'Memantau':'Siap')
 text('sub',live?(cal?'Progres '+data.progress+'%':'ESP32 terhubung'):info.running?info.phase:'ESP32 offline')
 $('progress').hidden=!cal;$('progress').firstElementChild.style.width=(data?.progress||0)+'%'
 const button=$('toggle')
 button.classList.toggle('on',active)
 const label=pending?'Menunggu respons…':!live?(info.running?'Periksa koneksi':'Hubungkan ESP32')+icon('right'):
    cal?'Jaga ruangan tetap tenang':!ready()?'Lihat gangguan':active?'Pemantauan aktif<b></b>':icon('power')+'Mulai pemantauan'
 if(button.dataset.label!==label){button.innerHTML=label;button.dataset.label=label}
 button.setAttribute('aria-label',active?'Matikan pemantauan':button.textContent)
 button.disabled=cal||!!pending
 $('cal').disabled=!live||cal||!!pending||!!data?.alarm
 $('test').disabled=!ready()||!!data?.alarm||!!pending
 const notice=!live?'':data.state==='FAULT'?'Periksa mikrofon dan sambungan GPIO 34, lalu kalibrasi ulang.':!data.sd?'microSD belum siap. Log lokal tidak tersimpan.':!info.allowed?'Notifikasi diblokir. Ketuk ikon lonceng untuk mengaturnya.':''
 text('notice',notice);$('notice').hidden=!notice
 text('tag',live?'Langsung':'Menunggu');$('tag').classList.toggle('live',live)
 text('ratio',fmt(data?.ratio));text('eta',data?.eta>0?fmt(data.eta):'—')
 text('sd','microSD '+(!live?'—':data.sd?'siap':'tidak siap'));text('wifi',live?'Wi-Fi '+data.rssi+' dBm':'Wi-Fi —')
 const sig=JSON.stringify([(info.history||[])[0],filter,info.config?.device])
 if(sig!==lastLog){lastLog=sig;logs()}
 $('bell').classList.toggle('warn',!info.allowed)
 $('fields').disabled=info.running
 text('connect',info.running?'Putuskan koneksi':'Hubungkan')
 $('connect').style.background=info.running?'#984636':''
 text('link',live?'Online':info.running?'Menunggu':'Offline');$('link').classList.toggle('live',live)
 text('message',info.running?info.phase+'. Putuskan koneksi untuk mengubah pengaturan.':'Jalankan Mulai Tempolong di laptop, lalu masukkan sandi akun ponsel.')
 text('permit',info.allowed?'Izin aktif. Biarkan koneksi berjalan agar alarm dapat diterima di latar belakang.':'Izinkan notifikasi agar peringatan muncul di ponsel.')
 text('notify',info.allowed?'Tes notifikasi':'Izinkan notifikasi')
}
function refresh(){
 const next=JSON.parse(Phone.info())
 if(!info.config){
   for(const [id,k] of Object.entries({name:'room',host:'host',port:'port',device:'device',user:'user'}))
     if(next.config?.[k])$(id).value=next.config[k]
   $('tls').checked=!!next.config?.tls;$('hint').hidden=$('tls').checked
   if(next.saved)$('pass').placeholder='Sandi tersimpan'
 }
 info=next;data=info.data||null
 if(pending){
    const p=pending.action
    const success=p==='ARM'?armed():p==='DISARM'?ready()&&!armed():p==='CALIBRATE'?calibrating():
      info.history?.[0]?.type==='TEST_ALARM'&&pending.id!==info.history[0].id
    if(success||Date.now()>pending.end){
      toast(success?({ARM:'Pemantauan aktif',DISARM:'Pemantauan berhenti',TEST:'Tes alarm dijalankan',CALIBRATE:'Kalibrasi dimulai'})[p]:'Belum ada konfirmasi ESP32. Cek koneksi.')
      pending=null
    }
 }
 const key=data?data.boot+':'+data.ms:'offline'
 if(key!==lastSample){
   if(!data||prevBoot!==data.boot||calibrating()&&data.progress===0)samples=[]
   prevBoot=data?.boot
   if(data)samples=(info.series||[]).map(([age,r])=>({time:Date.now()-age,r}))
   lastSample=key;plot()
 }
 paint()
}
$('toggle').onclick=()=>{
 if(!data){show('settings');return}
 if(!ready()){$('details').click();return}
 if(armed())sheet('Matikan pemantauan?','ESP32 berhenti memicu alarm. Koneksi dan pembacaan rasio tetap berjalan.','Matikan',()=>request('DISARM'))
 else request('ARM')
}
$('cal').onclick=()=>sheet('Kalibrasi ulang?','Pemantauan akan dimatikan. Diamkan ruangan selama 100 detik setelah stabilisasi. Aktifkan kembali setelah status Siap.','Mulai kalibrasi',()=>request('CALIBRATE'))
$('test').onclick=()=>sheet('Bunyikan alarm uji?','LED merah dan buzzer akan aktif selama 1,5 detik. Tes ini tidak mengirim peringatan deteksi.','Bunyikan',()=>request('TEST'))
$('details').onclick=()=>sheet('Detail perangkat',data?
 'ID perangkat  ·  '+info.config.device+'\nStatus  ·  '+info.phase+'\nKalibrasi  ·  '+data.progress+'%\nWi-Fi  ·  '+data.rssi+' dBm\nWaktu aktif  ·  '+Math.floor(data.ms/60000)+' menit\nPesan ADC terlewat  ·  '+data.lost+
 '\n\nRasio membandingkan energi suara selama 43 ms dengan 215 ms sebelumnya. Alarm memerlukan 10 evaluasi berurutan di atas ambang η saat pemantauan aktif.':
 'Hubungkan broker dan nyalakan ESP32 untuk melihat detail perangkat.')
$('notify').onclick=()=>Phone.test()
$('bell').onclick=()=>sheet('Notifikasi Android',$('permit').textContent+'\n\nTes notifikasi hanya memeriksa ponsel. Untuk menguji seluruh sistem, aktifkan pemantauan dan picu bunyi di dekat sensor.', $('notify').textContent,()=>Phone.test())
$('help').onclick=()=>sheet('Cara menghubungkan','1. Sambungkan ponsel dan ESP32 ke hotspot laptop.\n\n2. Jalankan Mulai Tempolong.cmd. Salin host, port, ID perangkat, pengguna dan sandi ke formulir.\n\n3. Gunakan firmware TempolongESP32. Tunggu kalibrasi, lalu tekan Mulai pemantauan.\n\nUntuk akses internet, gunakan broker TLS yang sama di ESP32 dan aplikasi.')
$('tls').onchange=()=>{$('port').value=$('tls').checked?8883:1885;$('hint').hidden=$('tls').checked}
$('connection').onsubmit=e=>{
 e.preventDefault()
 if(info.running){
    sheet('Putuskan koneksi?','Alarm lokal mengikuti status ESP32. Ponsel tidak akan menerima kejadian selama terputus.','Putuskan',()=>{Phone.stop();toast('Koneksi dihentikan')});return
 }
 const cfg={room:$('name').value.trim(),host:$('host').value.trim(),port:Number($('port').value),user:$('user').value.trim(),device:$('device').value.trim(),tls:$('tls').checked}
 const error=Phone.start(JSON.stringify(cfg),$('pass').value)
 if(error){toast(error);return}
 $('pass').value='';$('pass').placeholder='Sandi tersimpan'
 show('home');toast('Menghubungkan ke broker…')
}
refresh()
setInterval(()=>{if(!document.hidden)refresh()},500)
document.addEventListener('visibilitychange',()=>{if(!document.hidden)refresh()})
