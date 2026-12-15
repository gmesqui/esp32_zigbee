#!/usr/bin/env python3
"""Install and verify coordinator application images over Ethernet."""
import argparse
import hashlib
import http.client
import json
import struct
import sys
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PRODUCT = "esp32_zigbee3"
CHIPS = {0x17: "esp32c5", 0x0D: "esp32c6"}
SLOT_SIZE = 0x1E0000


def image_info(data):
    if len(data) < 288 or data[0] != 0xe9 or struct.unpack_from("<I", data, 32)[0] != 0xabcd5432:
        raise ValueError("Se esperaba un binario de aplicación ESP-IDF.")
    chip = CHIPS.get(struct.unpack_from("<H", data, 12)[0])
    product = data[80:112].split(b"\0")[0]
    if chip is None or product != PRODUCT.encode():
        raise ValueError("La imagen no es de un coordinador Zigbee C5/C6.")
    return chip, data[48:80].split(b"\0")[0].decode(), data[176:208].hex()


def validate_image(data):
    identity = image_info(data)
    if not 4096 <= len(data) <= SLOT_SIZE:
        raise ValueError("La imagen no cabe en la partición OTA.")
    if data[23] != 1 or hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError("El SHA-256 de la aplicación falta o no coincide.")
    return identity


def request(host, port, method, route):
    conn = http.client.HTTPConnection(host, port, timeout=10)
    try:
        conn.request(method, route)
        response = conn.getresponse()
        body = response.read()
        if response.status != 200:
            raise ValueError(f"{method} {route}: HTTP {response.status} {body[:150]!r}")
        return body
    finally:
        conn.close()


def info(host):
    return json.loads(request(host, 8082, "GET", "/ota"))


def network(host):
    obj = json.loads(request(host, 8080, "GET", "/api/status"))
    zb = obj["zigbee"]
    if not zb["ready"] or not all(k in zb for k in ("pan_id", "ext_pan_id", "coordinator_ieee", "channel")):
        raise ValueError("La identidad Zigbee aún no está disponible.")
    devices = {item["ieee"] for item in obj["devices"]}
    if len(devices) != obj["device_count"]:
        raise ValueError("El inventario Zigbee recibido está incompleto.")
    return zb, devices


def install(host, data):
    chip, version, elf = validate_image(data)
    before = info(host)
    if before["chip"] != chip or before["product"] != PRODUCT or not before["confirmed"]:
        raise ValueError("El coordinador no está confirmado o no corresponde a la imagen.")
    expected_slot = {"ota_0": "ota_1", "ota_1": "ota_0"}[before["slot"]]
    if before["next_slot"] != expected_slot or before["busy"] or len(data) > before["max_image_bytes"]:
        raise ValueError("El coordinador no está disponible para esta actualización.")
    original, devices = network(host)
    print(f"Enviando {len(data)} bytes a {host} ({chip}, versión {version}, {expected_slot})", flush=True)
    try:
        # Keep the normal WebSocket/status service available during this transfer.
        conn = http.client.HTTPConnection(host, 8082, timeout=190)
        try:
            conn.putrequest("POST", "/ota")
            conn.putheader("Content-Length", str(len(data)))
            conn.putheader("X-OTA-Boot-ID", before["boot_id"])
            conn.endheaders()
            for start in range(0, len(data), 65536):
                chunk = data[start:start+65536]
                conn.send(chunk)
                print(f"\rEnviado {(start+len(chunk))*100//len(data)} %", end="", flush=True)
            response = conn.getresponse()
            body = response.read()
            if response.status != 200:
                raise ValueError(f"HTTP {response.status}: {body[:150]!r}")
        finally:
            conn.close()
    except (OSError, http.client.HTTPException) as exc:
        print(f"\nTransferencia interrumpida ({exc}). Comprobando qué imagen arrancó.", flush=True)

    print("\nEsperando el arranque y la confirmación por Ethernet…", flush=True)
    deadline = time.monotonic() + 180
    last = "sin respuesta"
    while time.monotonic() < deadline:
        time.sleep(2)
        try:
            live = info(host)
            last = f"{live['slot']}, ELF {live['elf_sha256']}, confirmada={live['confirmed']}"
            if live["slot"] != expected_slot or live["elf_sha256"] != elf or not live["confirmed"]:
                continue
            restored, current = network(host)
            if any(restored[k] != original[k] for k in ("ext_pan_id", "pan_id", "coordinator_ieee", "channel")):
                raise RuntimeError("La identidad de la red Zigbee ha cambiado.")
            if not devices.issubset(current):
                raise RuntimeError("Faltan dispositivos del inventario anterior.")
            print(f"Confirmada {version} en {expected_slot}. Red y {len(devices)} dispositivos conservados.")
            return
        except (OSError, http.client.HTTPException, ValueError, KeyError) as exc:
            last = str(exc)
    raise RuntimeError(f"No se pudo confirmar la actualización. Último estado: {last}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    get = sub.add_parser("status")
    get.add_argument("host")
    upload = sub.add_parser("upload")
    upload.add_argument("host")
    upload.add_argument("image", type=Path)
    args = parser.parse_args()
    if args.action == "status":
        print(json.dumps(info(args.host), indent=2))
        return
    install(args.host, args.image.read_bytes())


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, RuntimeError, http.client.HTTPException) as exc:
        sys.exit(str(exc))
