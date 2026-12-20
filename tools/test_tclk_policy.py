"""Exercise the actual TCLK policy against a simulated stack and NVS."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "tools/tclk_host"


class TclkPolicyTest(unittest.TestCase):
    def test_policy(self):
        with tempfile.TemporaryDirectory() as work:
            tmp = Path(work)
            for name in ("tclk_policy.c", "tclk_policy.h"):
                shutil.copyfile(ROOT / "main" / name, tmp / name)
            for name in ("esp_err.h", "esp_zigbee_core.h", "esp_zigbee_secur.h",
                         "freertos/FreeRTOS.h", "button_handler.h", "utils.h",
                         "nvs.h", "zigbee_core.h"):
                header = tmp / name
                header.parent.mkdir(exist_ok=True)
                header.write_text('#include "host.h"\n')
            exe = tmp / "test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(tmp), "-I", str(HOST),
                            str(tmp / "tclk_policy.c"), str(HOST / "test.c"),
                            "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    unittest.main()
