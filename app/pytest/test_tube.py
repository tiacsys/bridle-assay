# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

import re

from twister_harness import Shell


def run(shell: Shell, command: str) -> str:
    return '\n'.join(shell.exec_command(command))


def tube(shell: Shell) -> tuple[int, int]:
    """Content and volume"""
    output = run(shell, 'tube status')
    match = re.search(r'holds: (\d+) ul, volume up to the detector: (\d+) ul', output)
    assert match, output
    return int(match[1]), int(match[2])


def test_new_tubes_are_empty_and_different(shell: Shell):
    volumes = set()
    for _ in range(8):
        run(shell, 'tube new')
        content, volume = tube(shell)
        assert content == 0 and 2850 <= volume <= 3150
        volumes.add(volume)
    assert len(volumes) > 1


def test_given_volume(shell: Shell):
    run(shell, 'tube new 6000')
    assert tube(shell) == (0, 6000)
    for volume in ('0', '-1', 'long', '1000001'):
        assert 'from 1 to 1000000' in run(shell, f'tube new {volume}')
    assert tube(shell) == (0, 6000)
