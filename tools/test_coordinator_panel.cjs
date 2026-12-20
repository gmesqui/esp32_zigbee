const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const test = require('node:test');
const source = fs.readFileSync(path.join(__dirname, '../main/ws_transport.c'), 'utf8');
const access = fs.readFileSync(path.join(__dirname, '../main/gateway_access.c'), 'utf8');
const panel = source.split('\n').filter(line => /^"async function j\(/.test(line))
  .map(line => JSON.parse(line)).join('\n');

test('el panel consulta y configura el coordinador directamente', async () => {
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
  assert.doesNotMatch(source, /gateway_(?:can_write|password|session|panel_authorized)|\/api\/access|deny_write/);
  assert.doesNotMatch(access, /Set-Cookie|Authorization|password/);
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

test('la página Eventos permite consultar el diagnóstico persistente', () => {
  const line = source.split('\n').find(line => line.includes('id=\\"page-events\\"'));
  assert.ok(line);
  const html = JSON.parse(line);
  assert.match(html, /<a href="\/api\/diagnostics">Ver diagnóstico persistente \(JSON\)<\/a>/);
  assert.doesNotMatch(html, /<form|<button/);
});

test('TCLK exige confirmación y mantiene separada la apertura del join', async () => {
  const calls = [], prompts = [];
  const elements = {};
  const ctx = vm.createContext({
    confirm: text => { prompts.push(text); return prompts.length > 1; },
    document: {getElementById: id => elements[id] ||= {}},
    j: async (url,opt) => calls.push({url,opt}),
    load: async () => {},
  });
  const policy = source.split('\n').filter(line => /^"(?:async )?function (?:renderTclk|setTclk)\(/.test(line))
    .map(line => JSON.parse(line)).join('\n');
  const {renderTclk,setTclk} = vm.runInContext(policy+'\n({renderTclk,setTclk})',ctx);
  renderTclk({zigbee:{ready:false}});
  assert.equal(elements.tclkLegacy.disabled,true);
  assert.equal(elements.tclkStrict.disabled,true);
  for (const active of [false,true]) {
    renderTclk({zigbee:{ready:true,tclk_legacy:active}});
    assert.equal(elements.tclkLegacy.disabled,active);
    assert.equal(elements.tclkStrict.disabled,!active);
  }
  renderTclk({zigbee:{ready:true,tclk_legacy:false,tclk_storage_error:true}});
  assert.equal(elements.tclkLegacy.disabled,true);
  assert.equal(elements.tclkStrict.disabled,false);
  assert.match(elements.tclkMode.textContent,/reiniciar/);
  await setTclk(true);
  assert.equal(calls.length,0);
  assert.match(prompts[0],/toda la red/);
  assert.match(prompts[0],/reiniciar/);
  await setTclk(true);
  await setTclk(false);
  assert.equal(calls.length,2);
  for (const [i,{url,opt}] of calls.entries()) {
    assert.equal(url,'/api/tclk');
    assert.equal(opt.method,'PUT');
    assert.deepEqual(JSON.parse(opt.body),{legacy:i === 0});
    assert.equal(opt.headers['X-Confirm-Action'],i === 0 ? 'tclk-legacy' : 'tclk-strict');
  }
});
