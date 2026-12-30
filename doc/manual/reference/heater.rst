.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Heater
######

The C functions are in the C API reference, see :api:`heater_set`.

Behavior
********

* A command changes the state before it returns. After a new target, ``reached``
  refers to the new target.
* The heater accepts a target from 25 °C to 94.5 °C with the emulated heater.
  It cannot cool, so a lower target is not possible. The highest target is the
  hard limit (95 °C) minus the largest rise between two measurements.
* If the sensor fails, or the temperature is above the hard limit, the heater
  switches off. It refuses a new target until the fault is gone. It does not
  start again on its own. ``trip`` in the state keeps the fault that switched
  the heater off, until the next command.
* ``heater_off()`` switches the element off itself, also if the sensor hangs.
  If the GPIO driver fails, the element can keep its power. Then
  ``heater_off()``, ``heater.off()`` and ``heater off`` report an error.
  Only the control thread switches it on.
* If a device is not ready at start, the element stays off and the fault stays.
* A separate thread publishes the state on ``heater_chan``. A listener that
  blocks delays the messages, not the heater.

.. _heater-priorities:

Priorities
**********

A lower number is a higher priority.

.. list-table::
   :header-rows: 1

   * - Thread
     - With scripts
     - Without
   * - Control thread of the heater
     - ``-2``
     - ``-2``
   * - Shell
     - ``12``
     - ``13``
   * - Publisher of the heater
     - ``13``
     - ``14``
   * - Script engine
     - ``14``
     -

Thus a script that calculates without an end does not stop the control loop, the
messages or the shell.

A listener of ``heater_chan`` that never returns stops the script engine, but not
the control loop or the shell. Then neither ``script stop`` nor ``script abort``
ends the script, ``teardown()`` does not run, and the heater stays on until the
listener returns. ``heater off`` still switches it off.

.. _heater-limit:

The limit
*********

The heater holds the limit only if these statements are true:

* The control thread runs on time. A cooperative thread that does not yield can
  delay it.
* The sensor returns, and it returns the correct temperature. The heater cannot
  find a wrong value that comes without an error.
* The values in devicetree are correct, above all the maximum heating rate.
* The GPIO driver of the heating element does not block.

If the sensor does not return, the element stays as it is until a command
switches the heater off.

Shell commands
**************

.. list-table::
   :header-rows: 1

   * - Command
     - Result
   * - ``heater set <temperature>``
     - Sets a target in °C, for example ``37`` or ``37.5``, and switches the
       heater on.
   * - ``heater off``
     - Switches the heater off.
   * - ``heater status``
     - Shows ``on``, ``temperature``, ``target``, ``reached`` and ``fault``.
   * - ``heater_plant sensor fail``
     - Emulation only: each measurement fails.
   * - ``heater_plant sensor ok``
     - Emulation only: the sensor works again.
   * - ``heater_plant status``
     - Emulation only: whether the element has power, and the temperature.

Lua functions
*************

A script has the table ``heater``. Temperatures are in °C.

.. list-table::
   :header-rows: 1

   * - Function
     - Result
   * - ``heater.set(temperature)``
     - Sets a target, switches the heater on and returns at once. Error: the
       target is out of range, or the heater has a fault.
   * - ``heater.off()``
     - Switches the heater off. Error: the GPIO driver failed.
   * - ``heater.reached()``
     - ``true`` if the heater is on and at the target. Right after ``set()``,
       it refers to the new target. Error: the heater has a fault, or a fault
       switched it off.
   * - ``heater.temperature()``
     - Last measured temperature. Error: the heater has a fault.

A person can change the heater while a script waits:

* ``heater set 30`` while a script waits for 60 °C ends the wait at 30 °C, and
  the script goes on.
* ``heater off`` keeps ``reached()`` ``false``.

Thus, give each wait a timeout.

After a short sensor failure, only ``reached()`` raises an error. A wait on
``temperature()`` goes on while the heater is off, until its timeout.

The heater tells the engine about each change, so ``wait_until`` sees it soon.
``script stop`` runs the ``teardown()`` of the script, ``script abort`` does
not. The script binding itself never switches the heater off. The application
does, see :ref:`outputs-off`.

.. _heater-methods:

Methods for a program on the PC
*******************************

With :doc:`the RPC <../tutorials/operate-from-a-program>`, a program calls these methods.
Temperatures are in °C.

.. list-table::
   :header-rows: 1
   :widths: 30 10 60

   * - Method
     - Claim
     - Parameters and result
   * - ``heater.set``
     - controls
     - ``target``: 25 to 94.5 °C with the emulated heater. Error: the heater has a fault.
   * - ``heater.off``
     - controls
     - None. Error: the GPIO driver failed.
   * - ``heater.status``
     - reads
     - ``on``, ``temperature`` (no value after a sensor failure), ``target``, ``reached``,
       ``fault`` and ``trip``. The last two are ``none``, ``sensor failure``,
       ``above the limit`` or ``device not ready``.

A method that ``controls`` returns ``busy`` while another part of the device has a claim. A
method that ``reads`` always answers.

A heater that a program switched on goes off when the program is gone, see
:ref:`gone-program`. The code is in ``subsys/heater/heater_rpc.c``.

Kconfig options
***************

.. list-table::
   :header-rows: 1

   * - Option
     - Default
     - Function
   * - ``CONFIG_BRIDLE_ASSAY_HEATER``
     - ``n``
     - The heater.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_SHELL``
     - ``y`` with the shell
     - The ``heater`` commands.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_LUA``
     - ``y`` with the script engine
     - The Lua functions.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_RPC``
     - ``y`` with the RPC
     - The methods for a program on the PC.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS``
     - ``100``
     - Time between two measurements.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_THREAD_PRIORITY``
     - ``-2``
     - Priority of the control thread.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_THREAD_STACK_SIZE``
     - ``1024``
     - Stack of the control thread.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_PUBLISHER_PRIORITY``
     - ``14``, with scripts ``13``
     - Priority of the thread that publishes the state. See
       :ref:`heater-priorities`.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_PUBLISHER_STACK_SIZE``
     - ``1024``
     - Stack of this thread. Listeners run on it.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_PLANT``
     - ``y`` with its node
     - The thermal model.
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_PLANT_SHELL``
     - ``y`` with the shell
     - The ``heater_plant`` commands.

Devicetree properties
*********************

Node ``tiac,assay-heater``, in millidegrees Celsius:

.. list-table::
   :header-rows: 1

   * - Property
     - Function
   * - ``heater-gpios``
     - Output of the heating element.
   * - ``sensor``
     - Sensor with the channel ``SENSOR_CHAN_AMBIENT_TEMP``.
   * - ``max-temperature-millicelsius``
     - The hard limit.
   * - ``max-heating-rate-millicelsius-per-second``
     - Fastest rise that the hardware can do.
   * - ``min-target-millicelsius``
     - The lowest target.
   * - ``tolerance-millicelsius``
     - Distance to the target that counts as reached. Default: 500. The build
       fails if it is less than the rise in one period.

The node ``tiac,assay-heater-plant`` sets the room temperature, the heating rate
and the cooling time of the thermal model.
