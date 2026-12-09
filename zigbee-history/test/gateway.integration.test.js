import assert from 'node:assert/strict';
import test from 'node:test';
import { once } from 'node:events';
import { createServer } from 'node:net';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { WebSocketServer } from 'ws';

test('WS captures preserve inventory, record a loss and close its gap after the next complete state', async t => {
  const directory = await mkdtemp(join(tmpdir(), 'zigbee-history-ws-'));
  const server = new WebSocketServer({host:'127.0.0.1', port:0});
  await once(server,'listening');
  const portProbe = createServer().listen(0,'127.0.0.1');
  await once(portProbe,'listening');
  const httpPort = portProbe.address().port;
  await new Promise(resolve => portProbe.close(resolve));
  const opening = once(server,'connection');
  const collector = spawn(process.execPath,['server.js'],{
    cwd:new URL('../',import.meta.url),
    env:{...process.env,PORT:String(httpPort),ZIGBEE_HISTORY_DB:join(directory,'test.sqlite'),
         ZIGBEE_HISTORY_GATEWAY_URL:`ws://127.0.0.1:${server.address().port}/ws`},
    stdio:'ignore',
  });
  t.after(async () => {
    const stopped = collector.exitCode === null ? once(collector,'exit') : Promise.resolve();
    collector.kill(); await stopped;
    for (const ws of server.clients) ws.terminate();
    await new Promise(resolve => server.close(resolve));
    await rm(directory,{force:true,recursive:true});
  });
  const [ws] = await opening;
  const api = `http://127.0.0.1:${httpPort}/api`;
  const id = '0x0011223344556677';
  const send = (type,data) => ws.send(JSON.stringify({type,data}));
  const chunk = (kind,generation,devices) => send(kind+'_chunk',{
    stream_id:kind+'-'+generation,generation,index:0,final:true,devices,
  });
  async function until(path, predicate) {
    for(let i=0;i<60;++i) {
      const result = await (await fetch(api+path)).json();
      if(predicate(result)) return result;
      await new Promise(resolve=>setTimeout(resolve,25));
    }
    assert.fail('El colector no alcanzó el estado esperado');
  }
  chunk('inventory',1,[{device_id:id,name:'Exterior',manufacturer:'Acme',model:'Luz',capabilities:['illuminance_sensor']}]);
  chunk('state',1,[{device_id:id, meta:{reachable:true},state:{illuminance:{value:100,unit:'lx'}}}]);
  await until('/status', s=>s.attributes?.length && s.devices[0].name==='Exterior');
  const added=await fetch(api+'/series',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({deviceId:id,metric:'illuminance'})});
  assert.equal(added.status,201);
  const status=await (await fetch(api+'/status')).json();
  const path='/history?hours=1&seriesId='+status.series[0].id;
  send('event',{device_id:null,event:'capture_gap',elapsed_ms:1000});
  await until(path,h=>h.gaps.some(g=>g.reason==='capture_loss' && g.ended_at==null));
  chunk('state',2,[{device_id:id,meta:{reachable:true},state:{illuminance:{value:101,unit:'lx'}}}]);
  await until(path,h=>h.gaps.some(g=>g.reason==='capture_loss' && g.ended_at!=null) && h.readings.some(v=>v.value===101));
});
