import {create} from './server.mjs'
import {randomBytes} from 'node:crypto'
import {existsSync,readFileSync,writeFileSync} from 'node:fs'
import {networkInterfaces} from 'node:os'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const cfg='local.private.json', header='../firmware/TempolongESP32/Secrets.h'
const key=()=>randomBytes(9).toString('hex')
if(!existsSync(cfg)){
  const host=process.argv[2]||'192.168.137.1'
  writeFileSync(cfg,JSON.stringify({host,port:1885,device:'kamar01',sensor:key(),phone:key()},null,2),{flag:'wx'})
}
const c=JSON.parse(readFileSync(cfg))
if(!/^(192\.168\.|10\.|172\.(1[6-9]|2\d|3[01])\.)/.test(c.host) || !/^[\d.]+$/.test(c.host))
  throw Error('Gunakan IPv4 privat laptop di LAN tepercaya.')
if(!existsSync(header)){
  const prior='../../esp32-acoustic-intruder/Secrets.h'
  const wifi=existsSync(prior)?readFileSync(prior,'utf8').split(/\r?\n/).filter(x=>/^constexpr char WIFI_(SSID|PASSWORD)\[\]/.test(x)):[]
  let src=readFileSync('../firmware/TempolongESP32/Secrets.example.h','utf8')
    .replace('192.168.137.1',c.host).replace('1885',String(c.port)).replace('kamar01',c.device)
    .replace('MQTT_PASS[] = "GANTI"', 'MQTT_PASS[] = "'+c.sensor+'"')
  if(wifi.length===2) src=src.replace(/^constexpr char WIFI_SSID.*\r?\nconstexpr char WIFI_PASSWORD.*$/m,()=>wifi.join('\n'))
  else console.log('Isi Wi-Fi di firmware/TempolongESP32/Secrets.h sebelum upload.')
  writeFileSync(header,src,{flag:'wx'})
}
if(!process.argv.includes('--init')){
  const ips=Object.values(networkInterfaces()).flat().filter(n=>n.family==='IPv4').map(n=>n.address)
  if(!ips.includes(c.host)) {
    console.error('IP '+c.host+' belum aktif. Nyalakan hotspot laptop atau sesuaikan host di broker/local.private.json dan MQTT_HOST di Secrets.h. IP lokal:',ips.filter(x=>/^(192\.168\.|10\.)/.test(x)))
    process.exit(1)
  }
  const {broker}=await create(c,c.host)
  console.log('TEMPOLONG | Broker lokal aktif. Biarkan jendela ini terbuka.\nHost:',c.host,'  Port:',c.port,'  ID:',c.device,'\nAkun: ponsel   Sandi:',c.phone,'\nJangan bagikan sandi atau tampilkan di presentasi.')
  broker.on('clientReady',client=>console.log('Terhubung:',client.role))
  broker.on('clientDisconnect',client=>console.log('Terputus:',client.role))
}

