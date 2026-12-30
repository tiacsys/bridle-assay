# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""The program app/client/operate.py with the application, over TCP."""

import re
import signal
import subprocess
import sys
import time
from pathlib import Path

import pytest
from twister_harness import DeviceAdapter, Shell

CLIENT = Path(__file__).parents[1] / 'client'
PROGRAM = CLIENT / 'operate.py'
# The client of the sample of Bridle, next to this repository in the workspace.
SAMPLE_CLIENT = Path(__file__).parents[3] / 'bridle' / 'samples' / 'rpc' / 'client.py'


def port(dut: DeviceAdapter) -> str:
    config = (Path(dut.device_config.app_build_dir) / 'zephyr' / '.config').read_text()
    return re.search(r'^CONFIG_RPC_TCP_PORT=(\d+)$', config, re.MULTILINE)[1]


def program(dut: DeviceAdapter) -> subprocess.Popen:
    return subprocess.Popen(
        [sys.executable, PROGRAM, f'--port={port(dut)}'],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        # A test run in the background can ignore Ctrl-C, and the program would too.
        preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL),
    )


def heater(shell: Shell) -> str:
    return '\n'.join(shell.exec_command('heater status'))


def test_operate(dut: DeviceAdapter, shell: Shell):
    run = program(dut)
    out, err = run.communicate(timeout=150)
    assert run.returncode == 0, err
    assert re.search(
        r'warm: 3[67]\.\d °C\nfilled: 5\.0 ml\nrecording\n'
        r'recording finished, missed samples: \d+, fluid: yes\n'
        r'signal-a: \d+ mV\n'
        r'script assay runs as run 1\nscript assay: done\n',
        out,
    ), out
    assert 'on: no' in heater(shell)


def wait_for_heater_off(shell: Shell):
    end = time.monotonic() + 30
    while 'on: no' not in heater(shell):
        assert time.monotonic() < end, heater(shell)
        time.sleep(0.5)


@pytest.mark.parametrize('how', ['killed', 'ctrl-c'])
def test_program_ends_early(dut: DeviceAdapter, shell: Shell, how):
    """The device notices that the program is gone, and switches the heater off."""
    run = program(dut)
    try:
        assert run.stdout.readline() == 'heating to 37 °C\n'
        assert 'on: yes' in heater(shell)
        if how == 'ctrl-c':
            run.send_signal(signal.SIGINT)
            _, err = run.communicate(timeout=20)
            assert run.returncode == 130, err
            assert err == 'stopped with Ctrl-C\n'
    finally:
        run.kill()
        run.wait()
    wait_for_heater_off(shell)


def test_script_is_stopped(dut: DeviceAdapter, shell: Shell):
    """A script that did not end as done is an error of the program."""
    run = program(dut)
    try:
        while 'script assay runs' not in (line := run.stdout.readline()):
            assert line, run.stderr.read()
        shell.exec_command('script stop')
        _, err = run.communicate(timeout=60)
    finally:
        run.kill()
    assert run.returncode == 1
    assert err.startswith('script assay: stopped'), err


def test_send_own_script(dut: DeviceAdapter):
    """The step of the tutorial: send a script, start it with a value, read the result."""
    lines = f'upload {CLIENT / "hold.lua"}\n'
    lines += 'script.start name=hold values={"target":45,"time":1}\nwait 1\n'
    run = subprocess.run(
        [sys.executable, SAMPLE_CLIENT, f'--port={port(dut)}'],
        input=lines,
        capture_output=True,
        text=True,
        timeout=120,
    )
    assert run.returncode == 0, run.stderr
    assert 'Done\nrun = 1' in run.stdout, run.stdout
    assert 'name = hold, result = done, error = None' in run.stdout, run.stdout
