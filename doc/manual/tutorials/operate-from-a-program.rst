.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Operate the device from a program on the PC
###########################################

A program on the PC heats, pumps and measures. It calls methods of the device over the RPC
(remote procedure call) service of Bridle. This works on ``native_sim``.

The RPC is off by default: with it, each program on the PC can control the device. It has
no login. So it has its own configuration file, ``app/rpc.conf``, and the port 8081 is
open only on the same PC. The file works alone, or together with ``live-view.conf``.

#. Install the Python package of the program, once:

   .. code-block:: console

      $ pip install -r bridle-assay/app/client/requirements.txt

#. Build the application with the RPC, and run it in real time:

   .. code-block:: console

      $ west build -p -b native_sim/native/64 bridle-assay/app -- \
            -DEXTRA_CONF_FILE=rpc.conf -DEXTRA_DTC_OVERLAY_FILE=rpc.overlay
      $ build/zephyr/zephyr.exe --rt

   ``rpc.overlay`` adds a file system in a simulated flash for your own scripts. To watch
   the values in the browser too, give both configuration files:
   ``-DEXTRA_CONF_FILE="live-view.conf;rpc.conf"``, see :doc:`../howto/watch-in-a-browser`.

#. In a second window, run the program:

   .. code-block:: console

      $ python bridle-assay/app/client/operate.py
      heating to 37 °C
      warm: 37.1 °C
      filled: 5.0 ml
      recording
      recording finished, missed samples: 0, fluid: yes
      signal-a: 710 mV
      script assay runs as run 1
      script assay: done

The program
***********

The file ``app/client/operate.py`` has a small client and these steps:

.. literalinclude:: ../../../app/client/operate.py
   :language: python
   :start-at: def operate(device):
   :end-before: def main():

``pump.home``, ``pump.move`` and ``measure.start`` return a number at once. The program asks
``pump.result`` or ``measure.result`` for this number until the command ended.

The client
==========

A message is a `CBOR <https://cbor.io>`_ list, with its length in front as 4 bytes. The
schema is ``subsys/rpc/rpc.cddl`` in Bridle.

.. literalinclude:: ../../../app/client/operate.py
   :language: python
   :start-at: class Device:
   :end-before: def operate(device):

After 5 s without a message, the device thinks that the program is gone. So the program sends
one each second while it waits, to be on the safe side: it waits with ``device.sleep()``,
not with ``time.sleep()``. This client does not connect again after a broken connection.

Scripts
*******

The last lines start the script ``assay`` of the device with values for its parameters,
see :ref:`assay-parameters`. ``script.result`` gives ``done``, ``failed``, ``stopped``,
``aborted``, or ``refused`` for a value outside the limits. The program ends with an error
if it is not ``done``. While a script runs, also one from the shell, the controlling
methods of the heater, the pump and measuring return ``busy``.

Send your own script
********************

A program can also send a script to the device. ``app/client/hold.lua`` holds the block at
a temperature for a time:

.. literalinclude:: ../../../app/client/hold.lua
   :language: lua
   :start-at: params

Send it with the client of the sample ``rpc`` of Bridle. It first lists all methods, then
it reads one command in each line. With the application still running:

.. code-block:: console

   $ python bridle/samples/rpc/client.py
   upload bridle-assay/app/client/hold.lua
   Done
   script.start name=hold values={"target":45,"time":5}
   run = 2 , boot = 82815919855830
   wait 2
   name = hold, result = done, error = None

``upload``, ``script.start`` and ``wait`` are what you type. Use the number of the run that
``script.start`` shows in ``wait``. The client also shows the events of the device. End it
with ``Ctrl-D``.

The device keeps the script until ``zephyr.exe`` ends: the flash is in the memory. A
board needs a real file system for this. This repository has no configuration for one:
``rpc.conf`` is only for ``native_sim``.

When the program is gone
************************

Run ``operate.py`` again, and press ``Ctrl-C`` while it heats. The program says goodbye,
and the console of the device shows at once:

.. code-block:: console

   <inf> rpc: The client said goodbye
   <wrn> heater: heater switched off, the program is gone

The same happens after an error of the program. A program that is killed says no goodbye.
Then the device waits 5 s, also if the connection closed, because the program can connect
again. What the shell switched on stays on. See :ref:`gone-program`.

The device counts its starts: the first value of ``session`` in ``hello`` changes with
each restart. Then the numbers of commands, recordings and runs begin again.

Methods
*******

The pages of the :ref:`heater <heater-methods>`, the :ref:`pump <pump-methods>` and
:ref:`measuring <measure-methods>` list all methods, with units and limits. A program can
also read this description from the device.
