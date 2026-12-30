#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

"""Heat, pump and measure from a program on the PC, and start a script.

The program talks to the RPC service of the device over TCP. Needs the Python package cbor2.
It is small: if the connection breaks, it stops. Then the device switches off what the program
switched on.
"""

import argparse
import contextlib
import socket
import struct
import sys
import time

import cbor2

# Types of the messages, see bridle/subsys/rpc/rpc.cddl
OPEN, HELLO, CALL, RESULT, ERROR, ALIVE, BYE = 0, 1, 2, 3, 4, 7, 8


class DeviceError(Exception):
    """A method refused the call."""


class Device:
    """A session with the device."""

    def __init__(self, host='127.0.0.1', port=8081):
        self.sock = socket.create_connection((host, port), timeout=5)
        self.last_id = 0
        self.send(OPEN, {'version': 1, 'client': 'operate.py'})
        kind, *content = self.receive()
        if kind != HELLO:
            raise DeviceError(content[2])
        # The time between two signs of life that the device asks for.
        self.interval = content[0]['interval'] / 1000

    def send(self, *message):
        data = cbor2.dumps(list(message))
        self.sock.sendall(struct.pack('>I', len(data)) + data)

    def read(self, size):
        data = b''
        while len(data) < size:
            part = self.sock.recv(size - len(data))
            if not part:
                raise ConnectionError('the device closed the connection')
            data += part
        return data

    def receive(self):
        (size,) = struct.unpack('>I', self.read(4))
        return cbor2.loads(self.read(size))

    def call(self, method, **params):
        """Call a method, such as 'heater.set', and return its result."""
        group, name = method.split('.')
        self.last_id += 1
        self.send(CALL, self.last_id, group, name, params)
        while True:
            # Skip the answers to alive, and the messages about claims.
            kind, *content = self.receive()
            if kind == RESULT and content[0] == self.last_id:
                return content[1]
            if kind == ERROR and content[0] in (self.last_id, None):
                raise DeviceError(f'{method}: {content[2]}')

    def sleep(self, seconds):
        """Wait, and tell the device that the program is still there."""
        end = time.monotonic() + seconds
        while (left := end - time.monotonic()) > 0:
            time.sleep(min(left, self.interval / 2))
            self.send(ALIVE)

    def wait(self, method, done, timeout=60, **params):
        """Call a method until done(result) is true, and return the result."""
        end = time.monotonic() + timeout
        while not done(result := self.call(method, **params)):
            if time.monotonic() > end:
                raise DeviceError(f'{method}: not done after {timeout} s')
            self.sleep(0.2)
        return result

    def finish(self, number):
        """Wait for the end of a pump command."""
        end = self.wait('pump.result', lambda r: r['result'] != 'running', command=number)
        if end['result'] != 'finished':
            raise DeviceError(f'pump command {number}: {end["result"]}')

    def close(self):
        """Say goodbye. The device then switches off what this program switched on."""
        self.send(BYE)
        # Ctrl-C can come in the middle of an answer. So do not read messages, only
        # wait until the device closes the connection.
        while self.sock.recv(1024):
            pass
        self.sock.close()


def operate(device):
    device.call('heater.set', target=37.0)
    print('heating to 37 °C', flush=True)
    state = device.wait('heater.status', lambda s: s['reached'])
    print(f'warm: {state["temperature"]:.1f} °C', flush=True)

    device.finish(device.call('pump.home')['command'])
    device.finish(device.call('pump.move', volume=5.0)['command'])
    print(f'filled: {device.call("pump.status")["volume"]:.1f} ml', flush=True)

    recording = device.call('measure.start', duration=5.0)['recording']
    move = device.call('pump.move', volume=-5.0, rate=1.0)['command']
    print('recording', flush=True)
    device.finish(move)
    result = device.wait('measure.result', lambda r: r['result'] != 'running', recording=recording)
    fluid = 'yes' if device.call('measure.status')['fluid'] else 'no'
    print(f'recording {result["result"]}, missed samples: {result["missed"]}, fluid: {fluid}')
    print(f'signal-a: {device.call("measure.value", channel="signal-a")["value"]} mV')

    device.call('heater.off')

    # The same steps as a script of the device, with other values. While it runs, the
    # device accepts only methods that read, and stop and abort of the script.
    values = {'volume': 2.0, 'incubate': 5}
    run = device.call('script.start', name='assay', values=values)['run']
    print(f'script assay runs as run {run}', flush=True)
    end = device.wait('script.result', lambda r: r['result'] is not None, timeout=300, run=run)
    if end['result'] != 'done':
        raise DeviceError(f'script assay: {end["result"]}: {end["error"]}')
    print('script assay: done')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0], allow_abbrev=False)
    parser.add_argument('--host', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8081)
    args = parser.parse_args()
    try:
        device = Device(args.host, args.port)
        try:
            operate(device)
        finally:
            # Say goodbye also after an error and after Ctrl-C.
            with contextlib.suppress(OSError):
                device.close()
    except KeyboardInterrupt:
        print('stopped with Ctrl-C', file=sys.stderr)
        sys.exit(130)
    except (OSError, DeviceError) as error:
        sys.exit(f'{error}')


if __name__ == '__main__':
    main()
