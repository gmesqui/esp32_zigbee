const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const test = require('node:test');
const source = fs.readFileSync(path.join(__dirname, '../main/ws_transport.c'), 'utf8');
const panel = source.split('\n').filter(line => /^"(let operatorKey|async function (getOperatorKey|j)\()/.test(line))
  .map(line => JSON.parse(line)).join('\n');

test('el panel solo solicita credencial al escribir y caduca una credencial rechazada', async () => {
  const submitted = ['a'.repeat(64), 'b'.repeat(64)];
  let dialogCount = 0;
  let nextStatus = 200;
  const calls = [];
  const ctx = vm.createContext({
    document: {
      body: {append() {}},
      createElement() {
        const value = submitted[dialogCount++];
        return {returnValue:'ok',showModal(){},remove(){},querySelector(){return {value};},
          addEventListener(event, callback){callback();}};
      },
    },
    fetch: async (url,opt) => {
      calls.push({url,opt});
      return {ok:nextStatus===200,status:nextStatus,json:async()=>({}),text:async()=> 'unauthorized'};
    },
  });
  const request = vm.runInContext(panel+'\nj',ctx);
  await request('/api/status');
  assert.equal(dialogCount,0);
  await request('/api/actions/reboot',{method:'POST'});
  assert.equal(calls.at(-1).opt.headers.Authorization,'Bearer '+submitted[0]);
  nextStatus=401;
  await assert.rejects(request('/api/config',{method:'PUT'}));
  nextStatus=200;
  await request('/api/config',{method:'PUT',headers:{'Content-Type':'application/json'}});
  assert.equal(calls.at(-1).opt.headers.Authorization,'Bearer '+submitted[1]);
  assert.equal(calls.at(-1).opt.headers['Content-Type'],'application/json');
  assert.match(panel,/type="password"/);
});
test('todas las rutas de escritura comprueban el token antes de mutar', () => {
  const routes = [...source.matchAll(/httpd_uri_t\s+\w+\s*=\s*\{([^}]+)\}/g)]
    .map(match=>match[1]).filter(route=>/\.method\s*=\s*HTTP_(POST|PUT|DELETE|PATCH)/.test(route));
  assert.ok(routes.length>=11);
  for(const route of routes) {
    const [,handler] = route.match(/\.handler\s*=\s*(\w+)/);
    const guard = 'static esp_err_t '+handler+'(httpd_req_t *req)\n{\n    if (!gateway_can_write(req)) return deny_write(req);';
    assert.ok(source.includes(guard),handler);
  }
});
test('los resets requieren el encabezado específico antes de borrar', () => {
  for (const [handler,action,call] of [
    ['web_post_zigbee_factory_reset_handler','zigbee-factory-reset','schedule_delayed_cb('],
    ['web_post_erase_device_cache_handler','erase-device-cache','nvs_cache_erase()'],
  ]) {
    const start=source.indexOf('static esp_err_t '+handler+'(');
    const body=source.slice(start,source.indexOf('\n}',start));
    const guard=body.indexOf('!gateway_confirms_action(req, "'+action+'")');
    const refusal=body.indexOf('return ESP_FAIL;',guard);
    assert.ok(guard >= 0 && refusal > guard && refusal < body.indexOf(call));
    assert.ok(source.includes("'"+action+"');"));
  }
});
