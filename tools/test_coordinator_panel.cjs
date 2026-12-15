const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const test = require('node:test');
const source = fs.readFileSync(path.join(__dirname, '../main/ws_transport.c'), 'utf8');
const access = fs.readFileSync(path.join(__dirname, '../main/gateway_access.c'), 'utf8');
const panel = source.split('\n').filter(line => /^"async function j\(/.test(line))
  .map(line => JSON.parse(line)).join('\n');

test('el panel usa la sesión de cookie del mismo origen y no añade credenciales Bearer', async () => {
  const calls = [];
  const ctx = vm.createContext({fetch: async (url,opt) => {
    calls.push({url,opt});
    return {ok:true,status:200,json:async()=>({}),text:async()=> ''};
  }});
  const request = vm.runInContext(panel+'\nj',ctx);
  await request('/api/status');
  await request('/api/config',{method:'PUT',headers:{'Content-Type':'application/json'}});
  assert.equal(calls[0].opt.method,undefined);
  assert.equal(calls[1].opt.method,'PUT');
  assert.equal(calls[1].opt.headers.Authorization,undefined);
  assert.match(source,/gateway_password_setup_allowed\(\)/);
  assert.match(source,/mode:c\.hidden\?'login':'setup'/);
  assert.match(source,/gateway_session_start\(req\)/);
  assert.match(access,/SESSION_COOKIE "zigbee_session="/);
});
test('todas las rutas de escritura exigen una sesión antes de mutar', () => {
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
