"""Offline checks against the actual C5/C6 build artifacts. Run in ESP-IDF."""
import contextlib
import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import coordinator_ota as ota
import check_ota_migration as migration

sys.path.insert(0, str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
from gen_esp32part import PartitionTable


class BuildChecks(unittest.TestCase):
    def test_inventory_requires_no_session(self):
        status = {"zigbee":{"ready":True,"pan_id":3,"ext_pan_id":"ab",
                            "coordinator_ieee":"cd","channel":14},
                  "devices":[{"ieee":"0011223344556677"}],"device_count":1}
        with patch.object(ota, "request", return_value=json.dumps(status).encode()) as request:
            zb, devices = ota.network("gateway")
        request.assert_called_once_with("gateway", 8080, "GET", "/api/status")
        self.assertEqual((zb["pan_id"], devices), (3, {"0011223344556677"}))

    def test_builds_and_migration(self):
        for name in ("esp32c5", "esp32c6"):
            with self.subTest(chip=name), tempfile.TemporaryDirectory() as tmp:
                build = ota.ROOT / ("build-" + name[-2:])
                app = (build / (ota.PRODUCT+".bin")).read_bytes()
                elf = (build / (ota.PRODUCT+".elf")).read_bytes()
                self.assertEqual(ota.image_info(app)[::2], (name, hashlib.sha256(elf).hexdigest()))
                self.assertLessEqual(len(app), ota.SLOT_SIZE)
                self.assertIn("#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1",
                              (build/"bootloader/config/sdkconfig.h").read_text())
                self.assertEqual(ota.validate_image(app)[0], name)
                with self.assertRaisesRegex(ValueError, "SHA-256"):
                    ota.validate_image(app[:-1])
                csv = "\n".join(f"{label},{t},{s},{off},{size}" for label, (t,s,off,size) in migration.OLD.items())
                old = PartitionTable.from_csv(csv).to_binary()
                flash = bytearray(b"\xff" * 0x400000)
                flash[0x8000:0x8000+len(old)] = old
                flash[0x40000:0x40000+len(app)] = app
                flash[0x2a000] = 0x55
                backup = Path(tmp)/"legacy.bin"
                backup.write_bytes(flash)
                with contextlib.redirect_stdout(io.StringIO()):
                    migration.check(backup, build)
                # A HomeKit C5 uses the same chip. Its product or layout must fail.
                flash[0x40000+80:0x40000+112] = b"homekit_ethernet_bridge".ljust(32,b"\0")
                backup.write_bytes(flash)
                with self.assertRaisesRegex(ValueError, "coordinador"):
                    migration.check(backup, build)
                flash[0x8000:0x8000+3072] = (build/"partition_table/partition-table.bin").read_bytes()
                backup.write_bytes(flash)
                with self.assertRaisesRegex(ValueError, "factory"):
                    migration.check(backup, build)

    def test_upload_protocol_and_confirmation(self):
        build = ota.ROOT / "build-c6"
        app = (build / (ota.PRODUCT+".bin")).read_bytes()
        chip, _, elf = ota.image_info(app)
        before = dict(product=ota.PRODUCT, chip=chip, confirmed=True, slot="ota_0", next_slot="ota_1", busy=False,
                      max_image_bytes=ota.SLOT_SIZE, boot_id="03"*8)
        after = dict(before, slot="ota_1", elf_sha256=elf)
        network = dict(ext_pan_id="ab", pan_id=3, coordinator_ieee="cd", channel=14)
        checker = self

        class Connection:
            def __init__(self, host, port, timeout):
                checker.assertEqual(port, 8082)
                self.headers = {}
                self.body = bytearray()
            def putrequest(self, method, uri):
                checker.assertEqual((method, uri), ("POST", "/ota"))
            def putheader(self, name, value):
                self.headers[name] = value
            def endheaders(self):
                pass
            def send(self, chunk):
                self.body.extend(chunk)
            def getresponse(self):
                h = self.headers
                checker.assertEqual(int(h["Content-Length"]), len(app))
                checker.assertEqual(self.body, app)
                checker.assertEqual(h["X-OTA-Boot-ID"], before["boot_id"])
                checker.assertEqual(set(h), {"Content-Length", "X-OTA-Boot-ID"})
                return self
            status = 200
            def read(self):
                return b"Rebooting"
            def close(self):
                pass

        for devices in ({"one"}, set()):
            with patch.object(ota, "info", side_effect=(before, after)), \
                 patch.object(ota, "network", side_effect=((network, {"one"}), (network, devices))), \
                 patch.object(ota.http.client, "HTTPConnection", Connection), \
                 patch.object(ota.time, "sleep"), contextlib.redirect_stdout(io.StringIO()):
                if devices:
                    ota.install("gateway", app)
                else:
                    with self.assertRaisesRegex(RuntimeError, "Faltan dispositivos"):
                        ota.install("gateway", app)


if __name__ == "__main__":
    unittest.main()
