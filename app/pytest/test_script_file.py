# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""zephyr.exe --script=<file>: output and exit code for each kind of end.

Needs a build with the shell on a pseudoterminal, so that stdout has the output
of the script only.
"""

import os
import signal
import subprocess
import time
from pathlib import Path

import pytest
from twister_harness import DeviceAdapter

SCRIPTS = Path(__file__).parents[1] / 'scripts'

@pytest.fixture
def exe(device_object: DeviceAdapter) -> Path:
    path = Path(device_object.device_config.app_build_dir) / 'zephyr' / 'zephyr.exe'
    if not path.exists():
        pytest.skip('only native_sim runs on the PC')
    return path


def run(exe: Path, script: Path, *options: str, **kwargs) -> subprocess.CompletedProcess:
    kwargs.setdefault('stdout', subprocess.PIPE)
    return subprocess.run([exe, f'--script={script}', *options], stderr=subprocess.PIPE,
                          text=True, errors='replace', stdin=subprocess.DEVNULL, timeout=30,
                          **kwargs)


def output(result: subprocess.CompletedProcess) -> list[str]:
    """All of stdout, without the line that native_sim writes about the pseudoterminal."""
    return [line for line in result.stdout.splitlines() if not line.startswith('uart ')]


def script(folder: Path, text: str, name: str = 't.lua') -> Path:
    path = folder / name
    path.parent.mkdir(exist_ok=True)
    path.write_text(text)
    return path


def test_sample(exe):
    result = run(exe, SCRIPTS / 'heat.lua')
    assert result.returncode == 0, result.stderr
    assert len(output(result)) == 1 and abs(float(output(result)[0]) - 37) <= 0.6, result.stdout
    assert result.stderr.splitlines() == ['script heat.lua: done']


def test_time_is_fast(exe, tmp_path):
    start = time.monotonic()
    result = run(exe, script(tmp_path, "function main() sleep(60) print('after') end\n"))
    assert result.returncode == 0, result.stderr
    assert output(result) == ['after']
    assert time.monotonic() - start < 10


@pytest.mark.parametrize('text, message', [
    ("function main()\n  local x\n  x.y = 1\nend\n", 't.lua:3:'),
    ("function main()\n  print(\nend\n", 't.lua:3:'),
    ("#!/usr/bin/env lua\nfunction main()\n  error('no')\nend\n", 't.lua:3: no'),
    ("x = string.rep('x', 10000000)\n", 'not enough memory'),
])
def test_failed(exe, tmp_path, text, message):
    result = run(exe, script(tmp_path, text))
    assert result.returncode == 1
    assert message in result.stderr
    assert output(result) == []


@pytest.mark.parametrize('text', ['', '#!/usr/bin/env lua\n', '-- long\n' * 20000])
def test_nothing_to_do(exe, tmp_path, text):
    assert run(exe, script(tmp_path, text)).returncode == 0


def test_numbers_as_on_the_device(exe, tmp_path):
    result = run(exe, script(tmp_path, "print(math.maxinteger, 16777216.0 + 1.0 == 16777216.0)\n"))
    assert output(result) == ['2147483647\ttrue']


def test_path_with_spaces(exe, tmp_path):
    result = run(exe, script(tmp_path, "print('found')\n", 'my scripts/a test.lua'))
    assert result.returncode == 0
    assert output(result) == ['found']
    assert 'script a test.lua: done' in result.stderr


def test_cannot_read(exe, tmp_path):
    large = script(tmp_path, '-' * (1024 * 1024 + 1))
    for path, reason in [(tmp_path / 'none.lua', 'No such file'),
                         (tmp_path, 'Is a directory'),
                         (large, 'larger than 1 MiB')]:
        result = run(exe, path)
        assert result.returncode == 2
        assert reason in result.stderr


@pytest.mark.parametrize('loop', ['while true do end', 'while true do sleep(1) end'])
def test_time_limit(exe, tmp_path, loop):
    result = run(exe, script(tmp_path, f'function main() {loop} end\n'), '--script-timeout=1')
    assert result.returncode == 5
    assert 'did not end in time' in result.stderr


@pytest.mark.parametrize('value', ['-1', '-5', '+1', ' 1', '1.5', 'abc', '4294967297'])
def test_wrong_time_limit(exe, tmp_path, value):
    result = run(exe, script(tmp_path, "print('ran')\n"), f'--script-timeout={value}')
    assert result.returncode == 1
    assert output(result) == []
    assert 'whole number' in result.stdout + result.stderr


def test_simulation_ends_before_the_script(exe, tmp_path):
    result = run(exe, script(tmp_path, "function main() sleep(100) end\n"), '--stop_at=1')
    assert result.returncode == 5
    assert 'ended before the script' in result.stderr


def test_alarm_blocked_by_the_parent(exe, tmp_path):
    result = run(exe, script(tmp_path, "while true do end\n"), '--script-timeout=1',
                 preexec_fn=lambda: signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGALRM}))
    assert result.returncode == 5


def test_output_that_cannot_be_written(exe, tmp_path):
    with open('/dev/full', 'w') as full:
        result = run(exe, script(tmp_path, "print('lost')\n"), stdout=full)
    assert result.returncode == 1
    assert 'cannot write the output' in result.stderr


@pytest.mark.parametrize('number', [signal.SIGINT, signal.SIGTERM, None])
def test_while_the_file_is_read(exe, tmp_path, number):
    """A FIFO without a writer: the read does not end."""
    fifo = tmp_path / 'fifo'
    os.mkfifo(fifo)
    limit = '--script-timeout=1' if number is None else '--script-timeout=20'
    process = subprocess.Popen([exe, f'--script={fifo}', limit], stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if number is not None:
        time.sleep(0.5)
        process.send_signal(number)
    assert process.wait(timeout=10) == (5 if number is None else 128 + number)



def test_boot(dut: DeviceAdapter):
    """Without --script. The only test of this file on a board that is not the PC."""
    dut.readlines_until(regex='bridle_assay: Bridle Assay started', timeout=30)
