# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""zephyr.exe --script=<file> with a user at the shell, which is on stdin and stdout."""

import signal
import subprocess
import time
from pathlib import Path

import pytest
from twister_harness import DeviceAdapter

WAITS = "function main() print('up') while true do sleep(1) end end\n" \
        "function teardown() print('teardown') end\n"


@pytest.fixture
def exe(device_object: DeviceAdapter) -> Path:
    path = Path(device_object.device_config.app_build_dir) / 'zephyr' / 'zephyr.exe'
    if not path.exists():
        pytest.skip('only native_sim runs on the PC')
    return path


def script(folder: Path, text: str, name: str = 't.lua') -> Path:
    path = folder / name
    path.parent.mkdir(exist_ok=True)
    path.write_text(text)
    return path


def start(exe: Path, folder: Path) -> subprocess.Popen:
    """Start a script that waits and return when it runs."""
    process = subprocess.Popen([exe, f'--script={script(folder, WAITS)}'],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, errors='replace')
    for line in process.stdout:
        if line.rstrip().endswith('up'):
            break
    return process


@pytest.mark.parametrize('command, code, teardown', [('stop', 3, True), ('abort', 4, False)])
def test_stopped_from_the_shell(exe, tmp_path, command, code, teardown):
    process = start(exe, tmp_path)
    out, _ = process.communicate(f'script {command}\n', timeout=30)
    assert process.returncode == code, out
    assert ('teardown' in out) == teardown, out


def test_interrupted(exe, tmp_path):
    process = start(exe, tmp_path)
    process.send_signal(signal.SIGINT)
    process.communicate(timeout=30)
    assert process.returncode == 128 + signal.SIGINT
