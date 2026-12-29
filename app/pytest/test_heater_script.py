# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re

from twister_harness import DeviceAdapter, Shell


def start(dut: DeviceAdapter, name: str) -> list[str]:
    """Start a script and return all lines until it ends."""
    dut.write(f'script start {name}\n'.encode())
    return dut.readlines_until(regex=f'script {name}: (done|failed)', timeout=90)


def test_heat(dut: DeviceAdapter, shell: Shell):
    text = '\n'.join(start(dut, 'heat'))
    assert 'script heat: done' in text
    temperature = re.search(r'\[heat\] (\d+\.\d+)', text)
    assert temperature and abs(float(temperature[1]) - 37) <= 0.6, text
    assert any('on: no' in line for line in shell.exec_command('heater status'))


def test_refused_target(dut: DeviceAdapter, shell: Shell):
    text = '\n'.join(start(dut, 'too_hot'))
    assert 'too_hot:6: the target must be from 25.0 to 94.5 C' in text


def test_sensor_failure(dut: DeviceAdapter, shell: Shell):
    shell.exec_command('heater_plant sensor fail')
    text = '\n'.join(start(dut, 'heat'))
    assert 'heater: sensor failure' in text
    shell.exec_command('heater_plant sensor ok')


def test_heat_and_dose(dut: DeviceAdapter, shell: Shell):
    text = '\n'.join(start(dut, 'dose'))
    assert 'script dose: done' in text
    # The emulated syringe tells what the motor really did.
    syringe = '\n'.join(shell.exec_command('syringe status'))
    assert re.search(r'volume: 5000 ul', syringe), syringe
