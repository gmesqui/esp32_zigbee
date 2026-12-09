// Loaded by the coordinator's configuration panel. Only public image metadata
// is kept across a reload; the operator key belongs to the panel's session.
(() => {
    if (location.pathname !== '/config') return;

    const form = document.getElementById('otaForm');
    const binary = document.getElementById('otaBin');
    const signature = document.getElementById('otaSignature');
    const install = document.getElementById('otaInstall');
    const check = document.getElementById('otaCheck');
    const dismiss = document.getElementById('otaDismiss');
    const installed = document.getElementById('otaInstalled');
    const result = document.getElementById('otaResult');
    const progress = document.getElementById('otaProgress');
    const storageKey = 'coordinator.ota.pending.v1';
    const chips = {esp32c5: 23, esp32c6: 13};
    let active = false;
    let info;
    let pending;
    try { pending = JSON.parse(sessionStorage.getItem(storageKey)); } catch {}

    function remember(value) {
        pending = value;
        try {
            if (value) sessionStorage.setItem(storageKey, JSON.stringify(value));
            else sessionStorage.removeItem(storageKey);
        } catch { /* The in-memory record still allows confirmation. */ }
    }

    function controls() {
        binary.disabled = signature.disabled = active;
        check.disabled = active;
        dismiss.hidden = active || !pending;
        install.disabled = active || Boolean(pending) || !info?.confirmed || info.busy ||
            !info.next_slot || !binary.files[0] || !signature.files[0];
    }

    async function readStatus() {
        const aborter = new AbortController();
        const timer = setTimeout(() => aborter.abort(), 4500);
        try {
            const response = await fetch('/api/ota', {cache: 'no-store', signal: aborter.signal});
            if (!response.ok) throw Error();
            const data = await response.json();
            if (data.product !== 'esp32_zigbee3' || !Object.hasOwn(chips, data.chip) ||
                !/^[0-9a-f]{16}$/i.test(data.boot_id) || !/^[0-9a-f]{64}$/i.test(data.elf_sha256) ||
                typeof data.slot !== 'string' || typeof data.confirmed !== 'boolean') throw Error();
            info = data;
            installed.textContent = data.version + ' · ' + data.chip.toUpperCase() + ' · ' + data.slot +
                (data.busy ? ' · actualización en curso' : data.confirmed ? ' · arranque confirmado' : ' · arranque en prueba');
            return data;
        } catch {
            info = null;
            installed.textContent = 'Estado del firmware no disponible.';
            throw Error('No se pudo consultar el estado OTA del coordinador.');
        } finally { clearTimeout(timer); }
    }

    async function imageIdentity(file, target) {
        if (file.size < 288 || !Number.isSafeInteger(target.max_image_bytes) ||
            file.size > target.max_image_bytes) throw Error('El binario no cabe en la partición de destino o está incompleto.');
        const header = new Uint8Array(await file.slice(0, 288).arrayBuffer());
        const view = new DataView(header.buffer);
        if (header[0] !== 0xe9 || view.getUint32(32, true) !== 0xabcd5432 ||
            view.getUint16(12, true) !== chips[target.chip]) throw Error('El binario no corresponde al chip del coordinador.');
        function field(start) {
            const bytes = header.subarray(start, start + 32);
            const end = bytes.indexOf(0);
            return new TextDecoder().decode(end < 0 ? bytes : bytes.subarray(0, end));
        }
        if (field(80) !== target.product) throw Error('El binario pertenece a otro producto.');
        const elf = Array.from(header.subarray(176, 208), b => b.toString(16).padStart(2, '0')).join('');
        if (/^0+$/.test(elf)) throw Error('El binario carece de identificador ELF.');
        return {elf, version: field(48), slot: target.next_slot, oldSlot: target.slot,
            oldBoot: target.boot_id, chip: target.chip};
    }

    async function readSignature(file) {
        if (file.size < 8 || file.size > 72) throw Error('Selecciona el archivo de firma ECDSA en formato DER.');
        const bytes = new Uint8Array(await file.arrayBuffer());
        if (bytes[0] !== 0x30 || bytes[1] !== bytes.length - 2) throw Error('La firma no tiene formato DER.');
        return btoa(String.fromCharCode(...bytes));
    }

    function upload(file, releaseSignature, token, bootId) {
        return new Promise(resolve => {
            const request = new XMLHttpRequest();
            request.open('POST', '/api/ota');
            request.timeout = 210000;
            request.setRequestHeader('Content-Type', 'application/octet-stream');
            request.setRequestHeader('Authorization', 'Bearer ' + token);
            request.setRequestHeader('X-Image-Signature', releaseSignature);
            request.setRequestHeader('X-OTA-Boot-ID', bootId);
            request.upload.onprogress = event => {
                progress.value = Math.min(100, Math.floor(100 * event.loaded / file.size));
                result.textContent = progress.value === 100 ? 'Imagen enviada. Verificando la firma en el coordinador…' :
                    'Enviando la aplicación · ' + progress.value + ' %';
            };
            request.onload = () => resolve(request.status);
            request.ontimeout = request.onerror = request.onabort = () => resolve(0);
            request.send(file);
        });
    }

    async function confirmBoot(responseLost = false) {
        const expected = pending;
        const deadline = Date.now() + 180000;
        result.textContent = responseLost ? 'Se perdió la respuesta de la carga. Comprobando qué firmware arranca…' :
            'Esperando el reinicio y la confirmación del firmware…';
        while (Date.now() < deadline) {
            let current;
            try { current = await readStatus(); } catch { /* Expected during a reboot. */ }
            if (current && current.boot_id !== expected.oldBoot) {
                if (current.slot === expected.oldSlot) {
                    remember(null);
                    throw Error('El coordinador volvió a arrancar en la partición anterior. La actualización no se confirmó.');
                }
                if (current.slot !== expected.slot || current.chip !== expected.chip || current.version !== expected.version ||
                    current.elf_sha256.toLowerCase() !== expected.elf) {
                    remember(null);
                    throw Error('El firmware en ejecución no coincide con la partición, versión o ELF de la imagen enviada.');
                }
                if (current.confirmed) {
                    remember(null);
                    progress.value = 100;
                    result.textContent = 'Actualización confirmada · ' + current.version + ' · ' + current.slot;
                    return;
                }
                result.textContent = 'La imagen enviada ha arrancado. Esperando la validación del coordinador…';
            }
            await new Promise(resolve => setTimeout(resolve, 2000));
        }
        result.textContent = 'No se ha podido confirmar el arranque. Usa «Comprobar estado» para volver a consultarlo.';
    }

    async function run(operation) {
        if (active) return;
        active = true;
        controls();
        try { await operation(); }
        catch (error) { result.textContent = error.message; }
        finally { active = false; controls(); }
    }

    binary.onchange = signature.onchange = controls;
    dismiss.onclick = () => {
        remember(null);
        result.textContent = 'Comprobación finalizada sin confirmar la actualización.';
        controls();
    };
    check.onclick = () => run(async () => {
        if (pending) await confirmBoot();
        else { await readStatus(); result.textContent = ''; }
    });
    form.onsubmit = event => {
        event.preventDefault();
        if (install.disabled) return;
        run(async () => {
            const file = binary.files[0];
            const signed = await readSignature(signature.files[0]);
            // Validate the selection before requesting the credential, then
            // recheck the coordinator in case it rebooted while the dialog was open.
            await imageIdentity(file, info);
            const token = await getOperatorKey();
            const current = await readStatus();
            if (current.busy || !current.confirmed || !current.next_slot ||
                current.next_slot === current.slot) throw Error('El coordinador no está disponible para actualizar.');
            const expected = await imageIdentity(file, current);
            remember(expected);
            progress.hidden = false;
            progress.value = 0;
            result.textContent = 'Enviando la aplicación…';
            const status = await upload(file, signed, token, expected.oldBoot);
            if (status === 409) {
                // Browsers can replay POST on a reused connection when no
                // response header arrived. The first request may have won.
                const now = await readStatus().catch(() => null);
                if (!now || now.busy || now.boot_id !== expected.oldBoot) {
                    await confirmBoot(true);
                    return;
                }
            }
            if (status >= 400 && status < 500) {
                remember(null);
                if (status === 401) operatorKey = '';
                const messages = {400: 'El coordinador rechazó la imagen.', 401: 'Clave de operador rechazada.',
                    403: 'El coordinador rechazó la firma de la aplicación.',
                    409: 'El coordinador tiene una actualización en curso o un arranque sin confirmar.',
                    413: 'La imagen supera el tamaño disponible.'};
                throw Error(messages[status] || ('El coordinador rechazó la carga (HTTP ' + status + ').'));
            }
            // A lost response can occur after the new boot partition was set.
            // Consult the device instead of repeating a flash write.
            await confirmBoot(status === 0 || status >= 500);
        });
    };
    run(async () => { if (pending) await confirmBoot(); else await readStatus(); });
})();
