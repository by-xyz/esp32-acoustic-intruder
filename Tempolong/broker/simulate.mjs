// Jalur pengujian mandiri. Hanya menerima koneksi dari komputer lokal dan emulator.
import {create} from './server.mjs'
import mqtt from 'mqtt'
import {existsSync,unlinkSync} from 'node:fs'
const cfg={device:'kamar01',port:1885,sensor:'testNodeOnly',phone:'testPhoneOnly'}
await create(cfg,'127.0.0.1')
const path='tempolong/kamar01/'
const sensor=mqtt.connect('mqtt://127.0.0.1:1885',{clientId:'esp-simulator',username:'sensor',password:cfg.sensor})
let t0=Date.now(), seq=0
const s={boot:1234,state:'READY',ms:0,armed:0,alarm:0,sd:1,progress:100,ratio:1,eta:7.75,rssi:-54,lost:0}
function publish(){
 s.ms=Date.now()-t0
 sensor.publish(path+'status',JSON.stringify(s))
}
function event(type){
 const msg=JSON.stringify({id:'1234-'+(++seq),type,ratio:s.ratio,eta:s.eta,ms:s.ms})
 sensor.publish(path+'event',msg,{qos:1})
 if(type==='DETECTED')sensor.publish(path+'event',msg,{qos:1})
 console.log(type)
}
sensor.on('connect',()=>{sensor.subscribe(path+'cmd',{qos:1});console.log('Simulator siap')})
sensor.on('message',(_,buf)=>{
 const [boot,ms,cmd]=String(buf).split(':')
 if(boot!=1234||Math.abs(s.ms-Number(ms))>10000)return
 if(cmd==='ARM'||cmd==='DISARM'){s.armed=Number(cmd==='ARM');event(cmd)}
 if(cmd==='TEST'){s.alarm=1;event('TEST_ALARM');setTimeout(()=>{s.alarm=0;publish()},1500)}
 if(cmd==='CALIBRATE'){s.armed=0;s.state='CALIBRATING';s.progress=0;event('DISARM')}
 publish()
})
setInterval(()=>{
 if(!sensor.connected)return
 if(s.state==='CALIBRATING' && ++s.progress>=100){s.state='READY';event('CALIBRATED')}
 if(!s.alarm)s.ratio=Number((0.45+Math.random()*1.4+(Math.random()<0.1?3:0)).toFixed(2))
 if(s.armed && existsSync('trigger.test')){
   unlinkSync('trigger.test')
   s.ratio=16.8;s.alarm=1;event('DETECTED')
   setTimeout(()=>{s.alarm=0;publish()},1500)
 }
 publish()
},1000)
