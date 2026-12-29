# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re
import time

import pytest
from twister_harness import DeviceAdapter, Shell

STATUS = re.compile(
    r'activity: (?P<activity>\w+), homed: (?P<homed>yes|no), '
    r'finished: (?P<finished>yes|no), volume: (?P<volume>-?\d+) ul, '
    r'moved: (?P<moved>-?\d+) ul, fault: (?P<fault>.*\S)'
)
SYRINGE = re.compile(r'volume: (-?\d+) ul, overrun: (yes|no)')


def run(shell: Shell, command: str) -> str:
    return '\n'.join(shell.exec_command(command))


def status(shell: Shell) -> dict:
    output = run(shell, 'pump status')
    match = STATUS.search(output)
    assert match, output
    return match.groupdict()


def syringe(shell: Shell) -> int:
    match = SYRINGE.search(run(shell, 'syringe status'))
    assert match and match[2] == 'no'
    return int(match[1])


def wait_idle(shell: Shell, timeout: float = 60) -> dict:
    end = time.monotonic() + timeout
    while (state := status(shell))['activity'] != 'idle':
        assert time.monotonic() < end, state
        time.sleep(0.5)
    return state


def home(shell: Shell):
    run(shell, 'syringe switches')
    run(shell, 'pump stop')
    run(shell, 'pump home')
    state = wait_idle(shell)
    assert (state['homed'], state['volume'], state['fault']) == ('yes', '0', 'none')


def only_on_the_pc(dut: DeviceAdapter):
    """In QEMU, a busy PC loses step interrupts, and the pump reports a motor failure."""
    if dut.device_config.type != 'native':
        pytest.skip('the timing of the pump is not reliable in QEMU')


def test_not_homed(shell: Shell):
    assert 'not homed' in run(shell, 'pump move 100')


def test_pump_5_ml(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    home(shell)
    run(shell, 'pump move 5000')
    state = wait_idle(shell)
    assert (state['finished'], state['volume'], state['moved']) == ('yes', '5000', '5000')
    assert syringe(shell) == 5000


def test_refused(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    home(shell)
    assert 'holds 0 ul of 10000 ul' in run(shell, 'pump move 10001')
    assert 'holds 0 ul' in run(shell, 'pump move -1')
    for rate in ('0', '-1', '2001'):
        assert 'from 1 to 2000' in run(shell, f'pump move 100 {rate}')
    for volume in ('much', '5.0', '99999999999'):
        assert 'Not a whole number' in run(shell, f'pump move {volume}')
    assert syringe(shell) == 0


def test_stop(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    home(shell)
    run(shell, 'pump move 10000 500')
    assert 'busy' in run(shell, 'pump move 1')
    time.sleep(1)
    run(shell, 'pump stop')
    state = status(shell)
    assert (state['activity'], state['homed'], state['finished']) == ('idle', 'yes', 'no')
    assert 0 < int(state['volume']) < 10000
    assert abs(int(state['volume']) - syringe(shell)) <= 3


def test_end_switch(dut: DeviceAdapter, shell: Shell):
    only_on_the_pc(dut)
    home(shell)
    run(shell, 'syringe switches -100 2000')
    run(shell, 'pump move 5000')
    state = wait_idle(shell)
    assert (state['homed'], state['finished'], state['fault']) == ('no', 'no', 'end switch')
    assert syringe(shell) == 2000
    assert 'Refused: fault: end switch' in run(shell, 'pump move -100')
    home(shell)
