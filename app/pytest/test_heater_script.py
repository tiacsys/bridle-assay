# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re
import time

import pytest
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


def only_on_the_pc(dut: DeviceAdapter):
    """In QEMU, a busy PC loses step interrupts, and the pump reports a motor failure."""
    if dut.device_config.type != 'native':
        pytest.skip('the timing of the pump is not reliable in QEMU')


def test_heat_and_dose(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    text = '\n'.join(start(dut, 'dose'))
    assert 'script dose: done' in text
    # Both at the same time: one after the other takes more than 8 s.
    assert int(re.search(r'done after (\d+) ms', text)[1]) < 7000, text
    # The emulated hardware tells what really happened.
    syringe = '\n'.join(shell.exec_command('syringe status'))
    assert re.search(r'volume: 5000 ul', syringe), syringe
    # teardown() switched the heater off: after a normal end, nothing else does.
    plant = '\n'.join(shell.exec_command('heater_plant status'))
    assert 'element: off' in plant, plant


def test_pump_stop_from_the_shell(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    dut.write(b'script start dose\n')
    time.sleep(1)
    dut.write(b'pump stop\n')
    text = '\n'.join(dut.readlines_until(regex='script dose: (done|failed)', timeout=90))
    assert 'pump: somebody else stopped the movement' in text
