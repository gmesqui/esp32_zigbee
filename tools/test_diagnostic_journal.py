#!/usr/bin/env python3
"""Exercise production journal against deterministic queue, clock and NVS stubs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    for name in ('diagnostic_journal.c', 'diagnostic_journal.h'):
        shutil.copy(root / 'main' / name, tmp / name)
    shutil.copy(root / 'tools/diagnostic_host/idf.h', tmp / 'idf.h')
    for name in ('esp_random.h', 'esp_timer.h', 'nvs.h', 'freertos/FreeRTOS.h', 'freertos/queue.h', 'freertos/semphr.h', 'freertos/task.h'):
        p = tmp / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text('#include "idf.h"\n')
    exe = tmp / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(tmp), str(root / 'tools/diagnostic_host/test.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
