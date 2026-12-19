import { Aedes } from 'aedes'
import net from 'node:net'
import {timingSafeEqual} from 'node:crypto'

export async function create(config, bind) {
  const base='tempolong/'+config.device+'/'
  const broker=await Aedes.createBroker({
    maximumPacketSize:2048, maxSubscriptions:3,
    authenticate(client, name, password, done) {
      const key=name==='sensor'?config.sensor:name==='ponsel'?config.phone:null
      const ok=!!(key && password && password.length===key.length && timingSafeEqual(password,Buffer.from(key)))
      if(ok) client.role=name
      done(null,ok)
    },
    authorizeSubscribe(client, sub, done) {
      const topics=client.role==='sensor'?['cmd']:['status','event']
      done(null,topics.some(t=>sub.topic===base+t)?sub:null)
    },
    authorizePublish(client,pkt,done) {
      const topics=client.role==='sensor'?['status','event']:['cmd']
      done(!pkt.retain && topics.some(t=>pkt.topic===base+t)?null:new Error('Akses ditolak'))
    }
  })
  const server=net.createServer(broker.handle)
  await new Promise((resolve,reject)=>server.once('error',reject).listen(config.port,bind,resolve))
  return {broker,server}
}

