#!/usr/bin/env python3
"""Consulta de solo lectura del diario Zigbee del coordinador."""
import argparse
import datetime
import json
import sys
import urllib.error
import urllib.request

TYPES = {1:'BOOT', 2:'ANNOUNCE', 3:'UPDATE', 4:'LEAVE', 5:'UNAVAILABLE',
         6:'PROBE', 7:'OFFLINE_TIMEOUT', 8:'TX_FAIL', 9:'COMMAND_TIMEOUT',
         10:'COMMAND_OBSERVED', 11:'ONLINE', 12:'ADDRESS_CHANGE'}


def ieee_arg(value):
    value = value.strip().replace(':', '').replace('-', '')
    if value.lower().startswith('0x'):
        value = value[2:]
    if len(value) != 16 or any(c not in '0123456789abcdefABCDEF' for c in value):
        raise argparse.ArgumentTypeError('El IEEE debe contener 16 dígitos hexadecimales')
    return '0x' + value.upper()


def utc_text(value):
    if not value:
        return 'hora no disponible'
    try:
        return datetime.datetime.fromtimestamp(value, datetime.timezone.utc).isoformat()
    except (ValueError, OverflowError, OSError):
        return f'hora inválida ({value})'


def format_snapshot(snapshot, ieee=None):
    records = snapshot['records']
    if ieee:
        records = [r for r in records if r['ieee'].upper() == ieee.upper()]
    lines = [f"Diario: {snapshot['count']}/{snapshot['capacity']} registros; "
             f"descartados={snapshot['dropped']}, sobrescritos={snapshot['overwritten']}, "
             f"errores de almacenamiento={snapshot['storage_errors']}"]
    if ieee:
        lines.append(f'Filtro IEEE {ieee}: no incluye eventos sin IEEE conocido, incluidos TX_FAIL.')
    for r in records:
        kind = TYPES.get(r['type'], f"DESCONOCIDO({r['type']})")
        nwk = f"0x{r['nwk']:04X}" if r['nwk'] != 0xffff else 'desconocida'
        lines.append(f"{utc_text(r['unix_seconds'])} boot={r['boot_id']:08X} "
                     f"uptime={r['uptime_ms']}ms {kind} IEEE={r['ieee']} NWK={nwk} "
                     f"arg0=0x{r['arg0']:08X} arg1=0x{r['arg1']:08X} "
                     f"repeticiones={r['repeats']} primera={r['first_uptime_ms']}ms "
                     f"primer_arg0=0x{r['first_arg0']:08X} primer_arg1=0x{r['first_arg1']:08X}")
    if not records:
        lines.append('Sin registros para la selección.')
    return '\n'.join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', default='esp32-zigbee.local')
    parser.add_argument('--ieee', type=ieee_arg, help='Filtrar por IEEE de 16 dígitos hexadecimales')
    parser.add_argument('--json', action='store_true', help='Mostrar respuesta original completa en JSON')
    args = parser.parse_args(argv)
    if args.json and args.ieee:
        parser.error('--json devuelve la respuesta completa y no admite --ieee')
    try:
        with urllib.request.urlopen(f'http://{args.host}:8080/api/diagnostics', timeout=10) as response:
            snapshot = json.load(response)
        print(json.dumps(snapshot, ensure_ascii=False, indent=2) if args.json else format_snapshot(snapshot, args.ieee))
    except urllib.error.HTTPError as exc:
        detail = ''
        try:
            body = json.load(exc)
            if isinstance(body, dict):
                detail = ' ' + json.dumps(body, ensure_ascii=False)
        except (ValueError, OSError):
            pass
        print(f'No se pudo consultar el diario: HTTP {exc.code}{detail}', file=sys.stderr)
        return 1
    except (OSError, ValueError, KeyError) as exc:
        print(f'No se pudo consultar el diario: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
