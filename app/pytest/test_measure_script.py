# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""The script record, and a recording after its script did not end as it should."""

import subprocess
import time
from pathlib import Path

import pytest
from twister_harness import DeviceAdapter, Shell

SCRIPT = Path(__file__).parents[1] / 'scripts' / 'record.lua'


def lines(dut: DeviceAdapter, until: str) -> str:
    return '\n'.join(dut.readlines_until(regex=until, timeout=30))


def status(shell: Shell) -> str:
    return '\n'.join(shell.exec_command('measure status'))


def test_record_one_minute(device_object: DeviceAdapter):
    exe = Path(device_object.device_config.app_build_dir) / 'zephyr' / 'zephyr.exe'
    if not exe.exists():
        pytest.skip('only native_sim runs on the PC')
    # Faster than real time
    result = subprocess.run([exe, f'--script={SCRIPT}'], stdin=subprocess.DEVNULL,
                            capture_output=True, text=True, errors='replace', timeout=30)
    assert result.returncode == 0, result.stderr
    assert 'fluid: false' in result.stdout
    assert 'recorded, missing samples: 0' in result.stdout


@pytest.mark.parametrize('command, end', [('stop', 'stopped'), ('abort', 'aborted')])
def test_recording_stops_with_the_script(dut: DeviceAdapter, shell: Shell, command, end):
    dut.write(b'script start record\n')
    lines(dut, 'fluid: ')
    time.sleep(0.5)
    assert 'recording: running' in status(shell)
    dut.write(f'script {command}\n'.encode())
    lines(dut, f'script record: {end}')
    assert 'recording: stopped' in status(shell)
