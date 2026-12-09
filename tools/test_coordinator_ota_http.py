"""Exercise both production OTA HTTP entry points on host with ESP-IDF's mbedTLS.

Run inside ESP-IDF 5.5.3 with a native C compiler, CMake and Ninja. Optional
MBEDTLS_HOST_BUILD reuses a native build of the SDK's bundled library.
All key material used by this test is generated for this invocation.
"""
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec


ROOT = Path(__file__).resolve().parents[1]


def fixture(work):
    data = bytearray((i % 251 for i in range(8301)))
    data[0] = 0xe9
    struct.pack_into("<H", data, 12, 13)
    struct.pack_into("<I", data, 32, 0xabcd5432)
    data[80:112] = b"esp32_zigbee3".ljust(32, b"\0")
    image = bytes(data)
    (work / "fixture.bin").write_bytes(image)
    key = ec.generate_private_key(ec.SECP256R1())
    other = ec.generate_private_key(ec.SECP256R1())
    public = key.public_key().public_bytes(serialization.Encoding.PEM,
                                           serialization.PublicFormat.SubjectPublicKeyInfo)
    digest = hashlib.sha256(image).digest()
    proof = b"esp32_zigbee3/upload/v1" + bytes([2])*32 + digest
    lines = ["const uint8_t test_public[] asm(\"_binary_ota_public_pem_start\") = "
             + json.dumps(public.decode()) + ";"]
    for name, value in (("release_sig", key.sign(image, ec.ECDSA(hashes.SHA256()))),
                        ("other_sig", other.sign(image, ec.ECDSA(hashes.SHA256()))),
                        ("upload_sig", key.sign(proof, ec.ECDSA(hashes.SHA256()))),
                        ("digest_b64", digest)):
        lines.append(f'static const char {name}[]="{base64.b64encode(value).decode()}";')
    (work / "fixture.h").write_text("\n".join(lines))


def main():
    sdk = Path(os.environ["IDF_PATH"])
    tls = sdk / "components/mbedtls/mbedtls"
    cjson = sdk / "components/json/cJSON"
    test = ROOT / "tools/ota_host"
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        build = Path(os.environ.get("MBEDTLS_HOST_BUILD", work / "tls"))
        if "MBEDTLS_HOST_BUILD" not in os.environ:
            subprocess.run(["cmake", "-S", str(tls), "-B", str(build), "-G", "Ninja",
                            "-DENABLE_TESTING=OFF", "-DENABLE_PROGRAMS=OFF",
                            "-DMBEDTLS_FATAL_WARNINGS=OFF"], stdout=subprocess.DEVNULL, check=True)
            subprocess.run(["cmake", "--build", str(build), "--parallel", "4"],
                           stdout=subprocess.DEVNULL, check=True)
        for name in ("coordinator_ota.c", "coordinator_ota.h"):
            shutil.copyfile(ROOT / "main" / name, work / name)
        includes = re.findall(r'#include "([^"]+)"', (work / "coordinator_ota.c").read_text()
                              + (work / "coordinator_ota.h").read_text())
        for name in set(includes):
            if name in {"cJSON.h", "coordinator_ota.h"} or name.startswith("mbedtls/"):
                continue
            h = work / name
            h.parent.mkdir(exist_ok=True, parents=True)
            h.write_text('#include "idf.h"\n')
        fixture(work)
        exe = work / "http-test"
        subprocess.run(["cc", "-std=gnu11", "-Werror=implicit-function-declaration",
                        "-I", str(work), "-I", str(test), "-I", str(tls / "include"),
                        "-I", str(cjson), str(test / "test.c"), str(cjson / "cJSON.c"),
                        str(build / "library/libmbedcrypto.a"),
                        str(build / "3rdparty/everest/libeverest.a"),
                        str(build / "3rdparty/p256-m/libp256m.a"), "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(work / "fixture.bin")], check=True)


if __name__ == "__main__":
    main()
