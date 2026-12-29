# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""The complete assay with its real duration, faster than real time."""

import subprocess
from pathlib import Path

import pytest
from twister_harness import DeviceAdapter

SCRIPT = Path(__file__).parents[1] / 'scripts' / 'full_assay.lua'

# The same in each run: a comparison of two runs finds the steps by their texts.
STEPS = ['detector is dry', 'syringe is full', 'warm', 'fluid detected', 'recorded',
         'syringe is empty', 'cold']


def test_full_assay(device_object: DeviceAdapter):
    exe = Path(device_object.device_config.app_build_dir) / 'zephyr' / 'zephyr.exe'
    if not exe.exists():
        pytest.skip('only native_sim runs on the PC')
    result = subprocess.run([exe, f'--script={SCRIPT}'], stdin=subprocess.DEVNULL,
                            capture_output=True, text=True, errors='replace', timeout=60)
    assert result.returncode == 0, result.stderr
    assert [line for line in result.stdout.splitlines() if line in STEPS] == STEPS, result.stdout
