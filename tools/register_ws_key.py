"""Historical tool for a removed coordinator API; retained for reference only."""

if __name__ == "__main__":
    raise SystemExit("Herramienta histórica: el coordinador actual ya no ofrece /ws-key.")
import argparse
import base64
import re
from pathlib import Path

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec

import coordinator_ota as ota


def register(host, ieee, digest, key):
    if not re.fullmatch(r'[0-9a-f]{64}', digest):
        raise ValueError('Se requiere la huella SHA-256 en hexadecimal minúsculo.')
    status = ota.info(host)
    network, _ = ota.network(host)
    if (status['product'] != ota.PRODUCT or not status['confirmed'] or status['busy']
            or network['coordinator_ieee'].upper() != ieee.upper()):
        raise ValueError('Comprueba la identidad y el estado del coordinador.')
    nonce = bytes.fromhex(status['nonce'])
    if len(nonce) != 32:
        raise ValueError('Desafío incorrecto.')
    verifier = bytes.fromhex(digest)
    signed = b'esp32_zigbee3/ws-key/v1' + nonce + verifier
    signature = key.sign(signed, ec.ECDSA(hashes.SHA256()))
    headers = {'X-WS-SHA256': base64.b64encode(verifier).decode(),
               'X-WS-Signature': base64.b64encode(signature).decode()}
    if ota.request(host, 8082, 'POST', '/ws-key', b'', headers) != b'WS verifier stored':
        raise RuntimeError('No se pudo confirmar el registro de la huella.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host')
    parser.add_argument('--ieee', required=True)
    parser.add_argument('--sha256', required=True, help='SHA-256 del texto del token sin salto de línea')
    parser.add_argument('--key', type=Path, default=ota.KEY)
    args = parser.parse_args()
    register(args.host, args.ieee, args.sha256, ota.signing_key(args.key))
    print('Huella de control WebSocket registrada.')
