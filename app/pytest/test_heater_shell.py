# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re
import time

from twister_harness import Shell

STATUS = re.compile(
    r'on: (?P<on>yes|no), temperature: (?P<temperature>-?\d+\.\d{3}) C, '
    r'target: (?P<target>-?\d+\.\d{3}) C, reached: (?P<reached>yes|no), '
    r'fault: (?P<fault>.*\S)'
)


def status(shell: Shell) -> dict:
    lines = shell.exec_command('heater status')
    matches = [m for line in lines if (m := STATUS.search(line))]
    assert matches, lines
    return matches[0].groupdict()


def run(shell: Shell, command: str) -> str:
    return '\n'.join(shell.exec_command(command))


def wait_for(shell: Shell, key: str, value: str, timeout: float = 30) -> dict:
    end = time.monotonic() + timeout
    while (state := status(shell))[key] != value:
        assert time.monotonic() < end, state
        time.sleep(0.5)
    return state


def test_heat_to_37(shell: Shell):
    run(shell, 'heater set 37')
    state = status(shell)
    assert (state['on'], state['target']) == ('yes', '37.000')

    state = wait_for(shell, 'reached', 'yes')
    assert abs(float(state['temperature']) - 37) <= 0.5


def test_off(shell: Shell):
    run(shell, 'heater set 37.5')
    run(shell, 'heater off')
    state = status(shell)
    assert (state['on'], state['reached'], state['target']) == ('no', 'no', '37.500')


def test_refused_targets(shell: Shell):
    for target in ('95', '-1', '24.9'):
        assert 'must be from 25.000 C to 94.500 C' in run(shell, f'heater set {target}')
    for target in ('warm', '1000', '37,5', '37.0001', '-', '.5'):
        assert 'Not a temperature' in run(shell, f'heater set {target}')
    state = status(shell)
    assert (state['on'], state['target']) == ('no', '0.000')


def test_sensor_failure(shell: Shell):
    run(shell, 'heater set 37')
    run(shell, 'heater_plant sensor fail')
    state = wait_for(shell, 'fault', 'sensor failure')
    assert (state['on'], state['reached']) == ('no', 'no')
    assert 'Refused: fault: sensor failure' in run(shell, 'heater set 37')

    run(shell, 'heater_plant sensor ok')
    state = wait_for(shell, 'fault', 'none')
    assert state['on'] == 'no'
