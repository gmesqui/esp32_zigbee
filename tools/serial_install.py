"""Install a coordinator over an identified ESP Serie session. Run inside ESP-IDF."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from check_ota_migration import NEW, OLD, checked_images, layout
from coordinator_ota import image_info


def verify_board(data, chip, initialize_blank):
    if len(data) != 0x400000:
        raise ValueError("Se necesita una copia completa de 4 MiB.")
    if initialize_blank:
        if data.count(0xff) != len(data):
            raise ValueError("La inicialización requiere flash completamente en blanco.")
        return
    table = layout(data[0x8000:0x9000])
    if table not in (OLD, NEW):
        raise ValueError("La tabla no corresponde a un coordinador.")
    if image_info(data[0x40000:])[0] != chip:
        raise ValueError("La aplicación instalada no coincide con el chip identificado.")
    if table == NEW:
        other = data[0x220000:]
        if other.count(0xff) != len(other) and image_info(other)[0] != chip:
            raise ValueError("La segunda imagen no corresponde al coordinador.")


def client(launcher, *args):
    if os.name == "nt" and Path(launcher).suffix.lower() in {".cmd", ".bat"}:
        proc = subprocess.run([launcher, "--args-stdin"], input=json.dumps(args),
                              capture_output=True, encoding="utf-8")
    else:
        proc = subprocess.run([launcher, *args], capture_output=True, encoding="utf-8")
    if proc.returncode:
        raise ValueError(proc.stdout.strip() or proc.stderr.strip() or "Error de ESP Serie")
    return json.loads(proc.stdout)


def wait_job(call, instance, command, *args):
    accepted = call(command, instance, *args)
    if accepted.get("instance") != instance or accepted.get("state") != "running":
        raise ValueError("ESP Serie no aceptó el trabajo solicitado.")
    job = accepted["job"]
    while True:
        status = call("status", instance, "--job", job)
        current = status["job"]
        if status["instance"] != instance or current["id"] != job or current["command"] != command:
            raise ValueError("La respuesta no corresponde al trabajo solicitado.")
        if current["state"] == "completed":
            return current["result"]
        if current["state"] != "running":
            raise ValueError(f"{command}: {current['state']}. {current.get('message', '')}")
        time.sleep(0.35)


def install(call, instance, mac, build, backup, initialize_blank=False):
    if not re.fullmatch(r"[a-f0-9]{24}", instance) or not re.fullmatch(r"(?:[A-F0-9]{2}:){5}[A-F0-9]{2}", mac):
        raise ValueError("Se requiere una instancia y una MAC explícitas.")
    if backup.exists() or not backup.parent.is_dir():
        raise ValueError("Selecciona una ruta de copia nueva en un directorio privado existente.")
    identity = ("--expected-mac", mac)
    info = wait_job(call, instance, "info", *identity)["device"]
    # esptool also reports the C6 secure-boot eFuse as the integer 0 or 1.
    security = [info.get(flag) for flag in ("secure_download", "flash_encryption", "secure_boot")]
    if (info["mac"] != mac or info["chip"] not in {"esp32c5", "esp32c6"}
            or info["flash_size"] != 0x400000
            or any(type(value) not in (bool, int) or value != 0 for value in security)):
        raise ValueError("La placa identificada no corresponde al destino.")
    images = checked_images(build, info["chip"])
    result = wait_job(call, instance, "read-flash", str(backup), *identity)
    data = backup.read_bytes()
    if len(data) != result["size"] or hashlib.sha256(data).hexdigest() != result["sha256"]:
        raise ValueError("La copia no coincide con la lectura de esta sesión.")
    verify_board(data, info["chip"], initialize_blank)
    with tempfile.TemporaryDirectory() as temp:
        segments = []
        for address, payload in sorted(images.items()):
            path = Path(temp) / f"{address:x}.bin"
            path.write_bytes(payload)
            segments.extend(("--segment", hex(address), str(path)))
        # ESP Serie checks the MAC again and verifies each complete sector before reboot.
        return wait_job(call, instance, "write-flash", *identity, *segments, "--run")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--instance", required=True)
    parser.add_argument("--expected-mac", required=True)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--backup", required=True, type=Path)
    parser.add_argument("--initialize-blank", action="store_true")
    default = str(Path(os.getenv("LOCALAPPDATA", ".")) / "ESPSerieWin/ESP-Serie.cmd") if os.name == "nt" else "esp-serie"
    parser.add_argument("--esp-serie", default=default)
    args = parser.parse_args()
    if "IDF_PATH" not in os.environ:
        parser.error("Activa el entorno ESP-IDF antes de iniciar la sesión de grabación.")
    sys.path.insert(0, str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
    import gen_esp32part  # Check the offline dependency before touching the board.
    result = install(lambda *parts: client(args.esp_serie, *parts), args.instance,
                     args.expected_mac.upper(), args.build.resolve(), args.backup.resolve(),
                     args.initialize_blank)
    print(json.dumps(result, ensure_ascii=False))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, KeyError) as exc:
        sys.exit(str(exc))
