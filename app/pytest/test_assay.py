# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""The script assay, and the heater after it did not end as it should."""

import re
import time

import pytest
from twister_harness import DeviceAdapter, Shell


def lines(dut: DeviceAdapter, until: str) -> str:
    return '\n'.join(dut.readlines_until(regex=until, timeout=60))


def plant(shell: Shell) -> tuple[str, int]:
    """What the emulated hardware does: the element and the temperature."""
    text = '\n'.join(shell.exec_command('heater_plant status'))
    match = re.search(r'element: (on|off), temperature: (-?\d+)', text)
    assert match, text
    return match[1], int(match[2])


def assert_no_power(shell: Shell):
    element, before = plant(shell)
    assert element == 'off'
    time.sleep(1)
    element, after = plant(shell)
    assert element == 'off' and after < before


def warm_up(dut: DeviceAdapter, shell: Shell):
    """Start the assay and return while it heats. The pump moves then, too."""
    if dut.device_config.type != 'native':
        pytest.skip('the timing of the pump is not reliable in QEMU')
    dut.write(b'script start assay\n')
    lines(dut, 'start at ')
    time.sleep(1)
    assert plant(shell)[0] == 'on'


def test_assay(dut: DeviceAdapter, shell: Shell):
    if dut.device_config.type != 'native':
        pytest.skip('the timing of the pump is not reliable in QEMU')
    dut.write(b'script start assay\n')
    text = lines(dut, 'script assay: (done|failed)')
    assert 'script assay: done' in text
    assert 'filled: 5.0 ml' in text and 'added: 5 ml' in text, text
    warm = re.search(r'warm: (\d+\.\d+) C', text)
    cold = re.search(r'cold: (\d+\.\d+) C', text)
    assert warm and abs(float(warm[1]) - 37) <= 0.6, text
    assert cold and float(cold[1]) < 30, text
    # The emulated syringe tells what the motor really did: it is empty again.
    syringe = '\n'.join(shell.exec_command('syringe status'))
    assert 'volume: 0 ul' in syringe, syringe
    assert_no_power(shell)


def test_stop(dut: DeviceAdapter, shell: Shell):
    warm_up(dut, shell)
    dut.write(b'script stop\n')
    lines(dut, 'script assay: stopped')
    assert_no_power(shell)


def test_abort(dut: DeviceAdapter, shell: Shell):
    warm_up(dut, shell)
    dut.write(b'script abort\n')
    lines(dut, 'script assay: aborted')
    assert_no_power(shell)


def test_heater_command_after_a_failed_script(dut: DeviceAdapter, shell: Shell):
    warm_up(dut, shell)
    dut.write(b'script abort\n')
    lines(dut, 'script assay: aborted')
    shell.exec_command('heater set 40')
    time.sleep(1)
    assert plant(shell)[0] == 'on'
    shell.exec_command('heater off')


def test_leave_the_prompt(dut: DeviceAdapter, shell: Shell):
    dut.write(b'script repl assay\n')
    time.sleep(0.5)
    dut.write(b'heater.set(60)\n')
    time.sleep(0.5)
    # Ctrl+C ends an input, not the prompt: the heater stays on.
    dut.write(b'sleep(100)\n')
    time.sleep(0.5)
    dut.write(b'\x03')
    time.sleep(0.5)
    dut.write(b'print(heater.temperature() > 0, "still here")\n')
    lines(dut, 'still here')
    # Ctrl+D leaves the prompt.
    dut.write(b'\x04')
    lines(dut, 'script assay: done')
    assert_no_power(shell)


@pytest.mark.parametrize('script, line', [
    ('assay', 'heat() fill() warm_up() add_liquid()'),
    ('full_assay', 'heater.set(37) check() fill() warm_up() push()'),
])
def test_long_line_at_the_prompt(dut: DeviceAdapter, shell: Shell, script, line):
    """With a loaded script, the prompt still has memory, also on a 64-bit CPU."""
    if dut.device_config.type != 'native':
        pytest.skip('the timing of the pump is not reliable in QEMU')
    dut.write(f'script repl {script}\n'.encode())
    time.sleep(0.5)
    # The echo of the line does not contain the word "typed".
    dut.write(f"{line} print('ty' .. 'ped')\n".encode())
    text = lines(dut, 'typed|not enough memory')
    assert 'not enough memory' not in text, text
    dut.write(b'\x04')
    lines(dut, f'script {script}: done')


def test_prompt_after_a_heater_command(dut: DeviceAdapter, shell: Shell):
    """A heater that was on before the prompt is off afterwards."""
    shell.exec_command('heater set 40')
    dut.write(b'script repl assay\n')
    time.sleep(0.5)
    dut.write(b'\x04')
    lines(dut, 'script assay: done')
    assert_no_power(shell)
