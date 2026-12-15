const assert = require('node:assert/strict');
const {before, after, test} = require('node:test');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const {chromium} = require(process.env.PLAYWRIGHT_PATH || 'playwright');

const main = path.join(__dirname, '../main');
const source = fs.readFileSync(path.join(main, 'ws_transport.c'), 'utf8');
const text = source.match(/static const char s_web_index_html\[\] =\s*\n([\s\S]*?)";\s*\n/)[1] + '"';
const html = text.split(/\r?\n/).map(line => JSON.parse(line)).join('');
const script = fs.readFileSync(path.join(main, 'coordinator_panel_ota.js'));
const login = `<!doctype html><form><input id="panelPassword"><button id="panelLogin" type="button">Entrar</button></form><script>
document.getElementById('panelLogin').onclick=async()=>{await fetch('/api/access',{method:'POST'});location.reload()};</script>`;
const prior = {product: 'esp32_zigbee3', version: 'old', chip: 'esp32c6', slot: 'ota_0',
    next_slot: 'ota_1', elf_sha256: '01'.repeat(32), boot_id: 'aaaa1111bbbb2222',
    confirmed: true, busy: false, max_image_bytes: 1966080};
const next = {...prior, boot_id: 'ccdd123456789012', version: 'candidate', slot: 'ota_1',
    next_slot: 'ota_0', elf_sha256: 'ab'.repeat(32)};
const der = Buffer.from([0x30, 6, 2, 1, 1, 2, 1, 1]);
const image = Buffer.alloc(65536);
image[0] = 0xe9;
image.writeUInt16LE(13, 12);
image.writeUInt32LE(0xabcd5432, 32);
image.write('candidate', 48);
image.write('esp32_zigbee3', 80);
image.fill(0xab, 176, 208);
let browser;
before(async () => { browser = await chromium.launch({executablePath: process.env.CHROME_PATH, args: [
    '--no-proxy-server', '--host-resolver-rules=MAP ota-panel.test 127.0.0.1',
]}); });
after(async () => { await browser?.close(); });

async function fixture(t) {
    const state = {info: {...prior}, posts: [], writes: 0, response: 200, authenticated:true};
    const server = http.createServer(async (req, res) => {
        if (req.url === '/config') return res.writeHead(200, {'Content-Type':'text/html; charset=utf-8'}).end(state.authenticated ? html : login);
        if (req.url === '/ui/firmware.js') return res.writeHead(200, {'Content-Type':'text/javascript'}).end(script);
        if (req.url === '/api/access') {
            state.authenticated = true;
            return res.writeHead(200, {'Set-Cookie':'zigbee_session=session'}).end('{}');
        }
        if (req.url !== '/api/ota') return res.writeHead(503).end();
        if (req.method === 'GET') return res.writeHead(state.authenticated ? 200 : 401, {'Content-Type':'application/json'}).end(JSON.stringify(state.authenticated ? state.info : {}));
        const chunks = [];
        for await (const chunk of req) chunks.push(chunk);
        state.posts.push({headers: req.headers, body: Buffer.concat(chunks)});
        if (state.rebootBeforeReply) {
            state.info = next;
            state.authenticated = false;
            return res.writeHead(409).end();
        }
        if (req.headers['x-ota-boot-id'] !== state.info.boot_id || state.info.busy) return res.writeHead(409).end();
        if (state.response === 0) {
            state.writes++;
            state.info.busy = true;
            return res.destroy();
        }
        if (state.response === 200) state.writes++;
        if (state.response === 401) state.authenticated = false;
        res.writeHead(state.response).end();
    });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const page = await browser.newPage();
    t.after(async () => {
        await page.close();
        server.closeAllConnections();
        await new Promise(resolve => server.close(resolve));
    });
    await page.goto('http://ota-panel.test:' + server.address().port + '/config');
    await page.waitForFunction(() => document.getElementById('otaInstalled').textContent.includes('arranque confirmado'));
    assert.deepEqual(await page.evaluate(() => [location.protocol, isSecureContext, !!crypto.subtle]), ['http:', false, false]);
    state.page = page;
    state.select = async (bin = image, sig = der) => {
        await page.locator('#otaBin').setInputFiles({name:'coordinator.bin', mimeType:'application/octet-stream', buffer:bin});
        await page.locator('#otaSignature').setInputFiles({name:'coordinator.sig', mimeType:'application/octet-stream', buffer:sig});
    };
    state.start = async () => {
        await state.select();
        await page.locator('#otaInstall').click();
    };
    state.message = async expected => {
        await page.waitForFunction(s => document.getElementById('otaResult')?.textContent.includes(s), expected);
    };
    return state;
}

test('carga en HTTP LAN, progreso, prueba del nuevo slot y confirmación tras recargar', async t => {
    const s = await fixture(t);
    await s.start();
    await s.message('Esperando el reinicio');
    assert.equal(s.posts.length, 1);
    assert.equal(s.posts[0].headers.authorization, undefined);
    assert.equal(s.posts[0].headers['x-image-signature'], der.toString('base64'));
    assert.equal(s.posts[0].headers['x-ota-boot-id'], prior.boot_id);
    assert.equal(s.posts[0].headers['x-image-sha256'], undefined);
    assert.deepEqual(s.posts[0].body, image);
    assert.equal(await s.page.locator('#otaProgress').evaluate(el => el.value), 100);
    assert.equal(await s.page.evaluate(() => JSON.stringify(sessionStorage).includes('password')), false);
    s.info = {...next, confirmed:false};
    s.authenticated = false;
    await s.page.locator('#panelPassword').waitFor();
    await s.page.locator('#panelPassword').fill('panel-password');
    await s.page.locator('#panelLogin').click();
    await s.message('Esperando la validación');
    await s.page.reload();
    s.info = next;
    await s.message('Actualización confirmada');
    assert.equal(s.writes, 1);
});

test('una respuesta de carga perdida puede terminar con el nuevo ELF confirmado', async t => {
    const s = await fixture(t);
    s.response = 0;
    await s.start();
    await s.message('Se perdió la respuesta');
    s.info = next;
    await s.message('Actualización confirmada');
    assert.equal(s.writes, 1);
});

for (const [status, message] of [[403,'rechazó la firma'], [409,'actualización en curso']]) {
    test('rechazo HTTP ' + status, async t => {
        const s = await fixture(t);
        s.response = status;
        await s.start();
        await s.message(message);
        assert.equal(await s.page.locator('#otaInstall').isEnabled(), true);
        assert.equal(s.posts.length, 1);
    });
}

test('una sesión caducada durante la confirmación pide volver a entrar y conserva el estado pendiente', async t => {
    const s = await fixture(t);
    await s.start();
    await s.message('Esperando el reinicio');
    s.info = next;
    s.authenticated = false;
    await s.page.locator('#panelPassword').waitFor();
    assert.equal(await s.page.evaluate(k => !!sessionStorage.getItem(k), 'coordinator.ota.pending.v1'), true);
    assert.equal(s.posts.length, 1);
});

test('una sesión caducada al enviar la carga pide entrar de nuevo sin retransmitir', async t => {
    const s = await fixture(t);
    s.response = 401;
    await s.start();
    await s.page.locator('#panelPassword').waitFor();
    assert.equal(await s.page.evaluate(k => !!sessionStorage.getItem(k), 'coordinator.ota.pending.v1'), true);
    assert.equal(s.posts.length, 1);
});

test('un 409 después del reinicio se resuelve consultando el ELF sin otra carga', async t => {
    const s = await fixture(t);
    s.rebootBeforeReply = true;
    await s.start();
    await s.page.locator('#panelPassword').waitFor();
    await s.page.locator('#panelPassword').fill('panel-password');
    await s.page.locator('#panelLogin').click();
    await s.message('Actualización confirmada');
    assert.equal(s.posts.length, 1);
});

for (const [state, message] of [
    [{...prior, boot_id:next.boot_id}, 'partición anterior'],
    [{...next, elf_sha256:prior.elf_sha256}, 'no coincide'],
]) {
    test('identifica ' + message + ' tras reiniciar', async t => {
        const s = await fixture(t);
        await s.start();
        await s.message('Esperando el reinicio');
        s.info = state;
        await s.message(message);
        assert.equal(s.posts.length, 1);
    });
}

test('una espera agotada se puede consultar de nuevo o descartar sin retransmitir', async t => {
    const s = await fixture(t);
    await s.start();
    await s.message('Esperando el reinicio');
    await s.page.evaluate(() => { const now = Date.now.bind(Date); Date.now = () => now() + 181000; });
    await s.message('No se ha podido confirmar');
    await s.page.locator('#otaDismiss').click();
    await s.message('sin confirmar');
    assert.equal(await s.page.locator('#otaInstall').isEnabled(), true);
    assert.equal(s.posts.length, 1);
});

test('rechaza chip, producto, tamaño y firma incorrectos antes de subir la imagen', async t => {
    const s = await fixture(t);
    const wrongChip = Buffer.from(image); wrongChip.writeUInt16LE(23, 12);
    const wrongProduct = Buffer.from(image); wrongProduct.write('other', 80);
    for (const [bin, sig, message] of [
        [wrongChip,der,'al chip'], [wrongProduct,der,'otro producto'], [image.subarray(0,200),der,'incompleto'],
        [image,Buffer.alloc(64),'formato DER'],
    ]) {
        await s.select(bin, sig);
        await s.page.locator('#otaInstall').click();
        await s.message(message);
        assert.equal(await s.page.locator('dialog').count(), 0);
    }
    assert.equal(s.posts.length, 0);
});
