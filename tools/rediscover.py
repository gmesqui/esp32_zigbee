"""Start IEEE discovery without opening permit-join."""
import argparse
import http.client
import coordinator_ota as ota


def lookup(host, coordinator, target):
    network, _ = ota.network(host)
    status = ota.info(host)
    if (int(network['coordinator_ieee'], 16) != coordinator or target == coordinator
            or not 0 < target < (1 << 64)-1 or not status['confirmed'] or status['busy']
            or status['product'] != ota.PRODUCT):
        raise ValueError('Identidad incorrecta o coordinador no disponible')
    conn = http.client.HTTPConnection(host, 8082, timeout=10)
    try:
        conn.request('POST', '/rediscover', body=b'', headers={'X-IEEE': f'{target:016X}'})
        response = conn.getresponse()
        body = response.read()
        if response.status != 200 or body != b'Lookup started':
            raise RuntimeError(f'No se inició la consulta: HTTP {response.status} {body!r}')
    finally:
        conn.close()
    print(f'Consulta iniciada para {target:016X}. Verifica REDISCOVER en consola y el estado del dispositivo.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host')
    parser.add_argument('coordinator', type=lambda v: int(v, 16))
    parser.add_argument('target', type=lambda v: int(v, 16))
    args = parser.parse_args()
    lookup(args.host, args.coordinator, args.target)
