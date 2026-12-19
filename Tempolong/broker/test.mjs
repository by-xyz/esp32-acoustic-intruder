import assert from 'node:assert/strict'
import mqtt from 'mqtt'
import {create} from './server.mjs'
import {once} from 'node:events'
const cfg={device:'unit',port:0,sensor:'test-sensor',phone:'test-app'}
const {server,broker}=await create(cfg,'127.0.0.1')
const url='mqtt://127.0.0.1:'+server.address().port
const clients=[]
async function client(name,pass){
 const c=await mqtt.connectAsync(url,{username:name,password:pass,reconnectPeriod:0,connectTimeout:3000})
 clients.push(c)
 return c
}
try{
 await assert.rejects(client('ponsel','wrong'))
 const a=await client('ponsel',cfg.phone)
 const s=await client('sensor',cfg.sensor)
 const prefix='tempolong/unit/'
 await a.subscribeAsync([prefix+'event',prefix+'status'])
 await s.subscribeAsync(prefix+'cmd')
 for(const [name,src,dst,payload] of [
   ['cmd',a,s,'1456:2100:ARM'],['event',s,a,'{"type":"DETECTED"}'],['status',s,a,'{"state":"READY"}']
 ]){
  const result=once(dst,'message',{signal:AbortSignal.timeout(2500)})
  await src.publishAsync(prefix+name,payload,{qos:1})
  const [t,p]=await result
  assert.equal(t,prefix+name);assert.equal(String(p),payload)
 }
 await assert.rejects(a.subscribeAsync(prefix+'cmd'),e=>e.packet?.granted?.[0]===128)
 const closed=once(a,'close',{signal:AbortSignal.timeout(3500)})
 a.publish(prefix+'event','{}')
 await closed
 console.log('LULUS: login, ACL, status, perintah, event, tolak akses lintas peran')
}finally{
 for(const c of clients)c.end(true)
 server.close();await broker.close()
}
