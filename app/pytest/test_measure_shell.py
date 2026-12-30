# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re
import time

import pytest
from twister_harness import Shell

STATUS = re.compile(
    r'recording: (?P<recording>\w+), samples: (?P<samples>\d+), missed: (?P<missed>\d+), '
    r'lost: (?P<lost>\d+), fluid: (?P<fluid>yes|no), fault: (?P<fault>.*\S)'
)


def run(shell: Shell, command: str) -> str:
    return '\n'.join(shell.exec_command(command))


def status(shell: Shell) -> dict:
    output = run(shell, 'measure status')
    match = STATUS.search(output)
    assert match, output
    return match.groupdict() | {'mv': dict(re.findall(r'(\S+): (-?\d+) mV', output))}


@pytest.fixture(autouse=True)
def dry(shell: Shell):
    run(shell, 'signals fluid 0')
    run(shell, 'measure stop')


def test_recording(shell: Shell):
    run(shell, 'measure start 2')
    assert status(shell)['recording'] == 'running'
    assert 'a recording runs' in run(shell, 'measure start 1')
    time.sleep(3)
    state = status(shell)
    assert state['recording'] == 'finished'
    # On a busy PC, QEMU misses samples. The service counts them.
    assert int(state['samples']) + int(state['missed']) == 200
    assert state['lost'] == '0'


def test_stop(shell: Shell):
    run(shell, 'measure start 60')
    run(shell, 'measure stop')
    assert status(shell)['recording'] == 'stopped'


def test_fluid(shell: Shell):
    # The noise is 50 mV.
    state = status(shell)
    assert state['fluid'] == 'no' and abs(int(state['mv']['fluid']) - 400) <= 55
    assert len(state['mv']) == 4
    run(shell, 'signals fluid 100')
    time.sleep(0.1)
    assert status(shell)['fluid'] == 'yes'
    # 1400 mV, between the two thresholds
    run(shell, 'signals fluid 50')
    time.sleep(0.1)
    assert status(shell)['fluid'] == 'yes'
    run(shell, 'signals fluid 0')
    time.sleep(0.1)
    assert status(shell)['fluid'] == 'no'


def test_refused(shell: Shell):
    for seconds in ('0', '-1', '1.5', 'long', '86401'):
        assert 'from 1 to 86400 whole seconds' in run(shell, f'measure start {seconds}')
    assert 'from 0 to 100' in run(shell, 'signals fluid 101')


def test_adc_fault(shell: Shell):
    run(shell, 'signals adc fail')
    time.sleep(0.5)
    assert status(shell)['fault'] == 'the ADC gives no samples'
    assert 'Refused: fault: the ADC' in run(shell, 'measure start 1')
    run(shell, 'signals adc ok')
    time.sleep(1.5)
    assert status(shell)['fault'] == 'none'
