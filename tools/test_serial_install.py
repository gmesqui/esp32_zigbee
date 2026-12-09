"""Verify the serial installation entry point with two simulated C5 products."""
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

from serial_install import install
from check_ota_migration import NEW, OLD

sys.path.insert(0, str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
from gen_esp32part import PartitionTable

MAC = "12:34:56:78:9A:BC"
INSTANCE = "c" * 24


def application(product):
    data = bytearray(512)
    data[0] = 0xe9
    struct.pack_into("<H", data, 12, 0x17)
    struct.pack_into("<I", data, 32, 0xabcd5432)
    data[80:80+len(product)] = product.encode()
    return data


def table(entries):
    csv = "\n".join(f"{name},{t},{s},{start},{size}," for name, (t,s,start,size) in entries.items())
    return PartitionTable.from_csv(csv).to_binary()


class SerialInstall(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.build = Path(temp.name)
        self.backup = self.build / "backup.bin"
        self.flash = bytearray(b"\xff" * 0x400000)
        self.calls = []
        self.mac = MAC
        self.sha_override = None
        self.secure_boot = False
        self.app = application("esp32_zigbee3")
        self.segments = {0x2000:self.app[:32], 0x8000:table(NEW), 0x3c000:b"\xff"*8192, 0x40000:self.app}
        files = {}
        for address, binary in self.segments.items():
            path = self.build / f"{address:x}.bin"
            path.write_bytes(binary)
            files[hex(address)] = path.name
        cfg = {"flash_files":files, "flash_settings":{"flash_size":"4MB"},
               "partition-table":{"file":"8000.bin"}, "extra_esptool_args":{"chip":"esp32c5"}}
        (self.build / "flasher_args.json").write_text(json.dumps(cfg))

    def seed(self, entries, product):
        pt = table(entries)
        self.flash[0x8000:0x8000+len(pt)] = pt
        self.flash[0x40000:0x40200] = application(product)

    def call(self, cmd, instance, *args):
        self.assertEqual(instance, INSTANCE)
        if cmd == "status":
            op = self.calls[-1]
            return {"instance":instance, "job":{"id":op, "command":op,
                    "state":"completed", "result":self.result}}
        self.calls.append(cmd)
        self.assertEqual(args[args.index("--expected-mac")+1], MAC)
        if cmd == "info":
            self.result = {"device":{"chip":"esp32c5", "mac":self.mac, "flash_size":len(self.flash),
                                      "secure_download":False, "flash_encryption":False, "secure_boot":self.secure_boot}}
        elif cmd == "read-flash":
            Path(args[0]).write_bytes(self.flash)
            self.result = {"size":len(self.flash), "sha256":self.sha_override or hashlib.sha256(self.flash).hexdigest()}
        elif cmd == "write-flash":
            actual = {int(args[i+1],0):Path(args[i+2]).read_bytes() for i,k in enumerate(args) if k == "--segment"}
            self.assertEqual(actual, self.segments)
            self.result = {"restart":"requested"}
        else:
            self.fail(cmd)
        return {"instance":instance, "job":cmd, "state":"running"}

    def run_install(self, blank=False):
        return install(self.call, INSTANCE, MAC, self.build, self.backup, blank)

    def test_valid_factory_and_ota_coordinators(self):
        for entries in (OLD, NEW):
            with self.subTest(entries=entries.keys()):
                self.seed(entries, "esp32_zigbee3")
                self.assertEqual(self.run_install()["restart"], "requested")
                self.assertEqual(self.calls, ["info","read-flash","write-flash"])
                self.assertEqual(self.backup.read_bytes(), self.flash)
                self.backup.unlink()
                self.calls.clear()

    def test_same_chip_different_product_never_writes(self):
        self.seed(OLD, "homekit_ethernet_bridge")
        with self.assertRaisesRegex(ValueError, "coordinador"):
            self.run_install()
        self.assertNotIn("write-flash",self.calls)

    def test_bootloader_for_another_chip_never_writes(self):
        self.seed(NEW, "esp32_zigbee3")
        loader = self.segments[0x2000].copy()
        struct.pack_into("<H", loader, 12, 0x0d)
        (self.build / "2000.bin").write_bytes(loader)
        with self.assertRaisesRegex(ValueError, "bootloader"):
            self.run_install()
        self.assertNotIn("write-flash", self.calls)

    def test_secure_or_unknown_boot_state_never_writes(self):
        for self.secure_boot in (True, 1, None, "0", 0.0):
            with self.subTest(secure_boot=self.secure_boot), self.assertRaises(ValueError):
                self.run_install()
            self.assertEqual(self.calls, ["info"])
            self.calls.clear()

    def test_numeric_zero_secure_boot_efuse(self):
        self.seed(OLD, "esp32_zigbee3")
        self.secure_boot = 0
        self.assertEqual(self.run_install()["restart"], "requested")

    def test_wrong_mac_or_stale_backup_never_writes(self):
        self.mac = "22:34:56:78:9A:BC"
        with self.assertRaises(ValueError):
            self.run_install()
        self.assertEqual(self.calls, ["info"])
        self.mac = MAC
        self.seed(OLD, "esp32_zigbee3")
        self.sha_override = "0"*64
        with self.assertRaisesRegex(ValueError, "copia"):
            self.run_install()
        self.assertNotIn("write-flash",self.calls)

    def test_blank_flag_requires_wholly_blank_flash(self):
        self.flash[10] = 0
        with self.assertRaisesRegex(ValueError, "blanco"):
            self.run_install(True)
        self.assertNotIn("write-flash",self.calls)
        self.flash[10] = 0xff
        self.backup.unlink()
        self.assertEqual(self.run_install(True)["restart"], "requested")

    def test_unknown_second_slot_and_wrong_build_rejected(self):
        self.seed(NEW, "esp32_zigbee3")
        self.flash[0x220000:0x220200] = application("homekit_ethernet_bridge")
        with self.assertRaises(ValueError):
            self.run_install()
        self.backup.unlink()
        (self.build/"40000.bin").write_bytes(application("homekit_ethernet_bridge"))
        with self.assertRaises(ValueError):
            self.run_install()
        self.assertNotIn("write-flash",self.calls)


if __name__ == "__main__":
    unittest.main()
