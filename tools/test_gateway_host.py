"""Run coordinator protocol and persistence regressions using the host C compiler.

IDF_PATH supplies the same cJSON implementation as the firmware. Radio, NVS
and the RTOS clock are replaced with deterministic fixtures.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
TEST = ROOT / "tools/gateway_host"
FILES = ["gateway_access", "command_watch", "client_actions", "device_endpoint", "device_manager",
         "nvs_cache", "ws_model", "ws_protocol", "ws_client_session"]
SHIMS = ["button_handler.h","device_interview.h","zcl/esp_zigbee_zcl_on_off.h","esp_app_desc.h", "esp_random.h", "esp_log.h", "nvs.h", "nvs_flash.h", "esp_timer.h",
         "freertos/FreeRTOS.h", "freertos/semphr.h", "freertos/event_groups.h",
         "esp_zigbee_core.h", "zcl/esp_zigbee_zcl_command.h", "report_config.h",
         "esp_http_server.h", "utils.h", "zcl_handler.h"]

def main():
    cjson = Path(os.environ["IDF_PATH"]) / "components/json/cJSON"
    with tempfile.TemporaryDirectory() as work:
        tmp = Path(work)
        for stem in FILES:
            for ext in (".c", ".h"):
                shutil.copy2(MAIN / (stem + ext), tmp)
        for name in ("zb_events.h", "ws_transport.h", "diagnostic_journal.h"):
            shutil.copy2(MAIN / name, tmp)
        for name in SHIMS:
            dest = tmp / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text('#include "host.h"\n')
        sources = [str(tmp / (stem + ".c")) for stem in FILES]
        exe = tmp / "gateway-test"
        subprocess.run(["cc", "-std=gnu11", "-O1", "-Werror=implicit-function-declaration",
                        "-ffunction-sections", "-fdata-sections",
                        "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections",
                        "-I", str(tmp), "-I", str(TEST), "-I", str(cjson),
                        *sources, str(cjson / "cJSON.c"), str(TEST / "test.c"),
                        "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

if __name__ == "__main__":
    main()
