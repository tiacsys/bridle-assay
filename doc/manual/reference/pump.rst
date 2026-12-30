.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Syringe pump
############

The C functions are in the C API reference, see :api:`pump_move`.

Behavior
********

* The volume of the syringe is 0 when it is empty. A positive move draws liquid
  into the syringe, a negative move pushes it out.
* The pump does not know the position at start. It refuses a move until
  homing is done. Homing empties the syringe.
* A command changes the state before it returns. ``finished`` is true only if
  the last command ran to its end.
* Each command has a number. ``pump_command_result()`` tells for the last 8
  numbers: running, finished, stopped or failed. In the state, ``ended`` and
  ``result`` show the last command that ended.
* The pump takes one command at a time. It refuses a command while one runs.
  A move ends by itself, also if nobody waits for it.
* The pump refuses a volume that does not fit into the syringe.
* ``pump_stop()`` stops the motor at once. After a stopped move, the pump knows
  the volume. The exact value is there when the control thread ran. Before
  that, an interrupt, a caller with interrupts locked or a cooperative thread
  can read one step less.
* A movement that takes a tenth and half a second longer than planned is a
  motor failure.
* An end switch stops the motor in its interrupt. During a move, this is a
  fault. A switch that was closed at the start of a movement is not looked at,
  because it can bounce. After a fault, the pump is not homed. ``pump_home()`` clears the
  fault.
* A separate thread publishes the state on ``pump_chan``. A listener that
  blocks delays the messages, not the pump.

Limits
******

* The resolution of the volume is one motor step. The plunger stands at the
  nearest step, at most half a step from the commanded volume. The error does
  not add up over many moves.
* The pump knows no valve. ``home()`` pushes out what is left, to the same place
  as a later move: with the emulation, into the :doc:`tube <tube>`.
* The pump counts motor steps. It cannot find a motor that loses steps, except
  at an end switch.
* The pump finds a stopped motor only if the driver does not finish its steps
  in time. A motor that stalls while the driver counts stays hidden.
* A heavy interrupt load can slow the steps so much that the time limit reports
  a motor failure. This happened on ``native_sim`` with 20 % load.
* If the empty switch never closes, homing moves at most the syringe volume and
  2.25 switch distances (10225 µl with the emulated pump). Without a known
  position, it can then drive the plunger into its mechanical end. After a good
  homing and without a fault since then, it stops half a switch distance after
  the switch.
* After the fault ``homing failed``, check the empty switch before you home
  again. The pump no longer knows the position: with a dead switch, the next
  homing drives into the end of the syringe.
* If somebody moves the plunger by hand, the next homing can fail. Run it
  again.
* The GPIO drivers of the motor and of the switches do not block.
* Give the stepper controller a counter. Without one, Zephyr times the steps
  with the system clock, and the flow rate is much too low.

Shell commands
**************

.. list-table::
   :header-rows: 1

   * - Command
     - Result
   * - ``pump home``
     - Finds the empty end.
   * - ``pump move <ul> [<ul per second>]``
     - Draws or pushes out a volume. Without a rate: the highest rate.
   * - ``pump stop``
     - Stops at once.
   * - ``pump status``
     - Shows ``activity``, ``homed``, ``finished``, ``volume``, ``moved`` and
       ``fault``.
   * - ``syringe status``
     - Emulation only: what the syringe really holds.
   * - ``syringe switches [<empty ul> <full ul>]``
     - Emulation only: moves the end switches. Without values: resets them.

Lua functions
*************

A script has the table ``pump``. Volumes are in ml, rates in ml per second.

.. list-table::
   :header-rows: 1

   * - Function
     - Result
   * - ``pump.home()``
     - Starts homing and returns at once.
   * - ``pump.move(volume [, rate])``
     - Starts a move and returns at once. A negative volume pushes out. Without
       a rate: the highest rate.
   * - ``pump.stop()``
     - Stops at once, also a command of somebody else. Error: the stepper
       controller failed.
   * - ``pump.finished()``
     - ``true`` if the last command of this script ran to its end, ``false``
       while it runs.
   * - ``pump.volume()``
     - Volume in the syringe. Error: the pump has a fault or is not homed.

A volume is rounded to the nearest µl: ``pump.move(1/3)`` moves 333 µl, three
times 999 µl. A volume that rounds to 0 µl, for example ``0.0004``, is an
error. The plunger stands at the nearest motor step, see `Limits`_. A movement below one step (2.5 µl) does not move anything.

The last command of the script
==============================

``finished()`` is about the last command that this script started, never about a
command of the shell. It raises an error if:

* the pump has a fault,
* the script gave no command yet. Each script starts without one,
* somebody else stopped the movement,
* the pump forgot the result, after 8 more commands, before the script asked.

After ``pump.stop()`` of the script itself, ``finished()`` is ``true``.

The script cannot miss this error: if it did not ask with ``finished()``, the
next ``move()`` or ``home()`` raises it, once. While the own command runs,
``move()`` and ``home()`` raise ``pump: busy``. This also holds for two
functions in ``parallel()``: wait for ``finished()`` before the next command.

A command of somebody else after the own command ran to its end does not raise
an error. ``volume()`` shows what the syringe holds.

If ``move()`` or ``home()`` raises an error and the script catches it with
``pcall()``, ``finished()`` still answers for the command before.

A function with more arguments than listed raises an error.

``script abort`` does not run ``teardown()``. The application then stops the
pump, see :ref:`outputs-off`.

.. _pump-methods:

Methods for a program on the PC
*******************************

With :doc:`the RPC <../tutorials/operate-from-a-program>`, a program calls these methods.
Volumes are in ml and flow rates in ml/s, as in scripts. The limits are those of the
emulated pump.

.. list-table::
   :header-rows: 1
   :widths: 25 10 65

   * - Method
     - Claim
     - Parameters and result
   * - ``pump.home``
     - controls
     - Result: ``command``, the number of this command.
   * - ``pump.move``
     - controls
     - ``volume``: -10 to 10 ml, positive draws in. ``rate``: 0.001 to 2 ml/s, default
       2 ml/s. Result: ``command``. Errors: busy, not homed, the volume does not fit, a fault.
   * - ``pump.stop``
     - controls
     - None. Stops each command, also one of the shell.
   * - ``pump.result``
     - reads
     - ``command``: a number. Result: ``result`` is ``running``, ``finished``, ``stopped``,
       ``failed`` or ``replaced``, and ``latest`` is the number of the newest command.
       ``replaced``: newer commands came, and the pump forgot the result. It remembers
       the last 8.
   * - ``pump.status``
     - reads
     - ``activity`` (``idle``, ``homing``, ``moving``), ``homed``, ``finished``, ``volume``
       (ml, no value without homing or after a fault), ``moved`` (ml), ``fault``,
       ``command`` (newest), ``ended`` (newest that ended) and ``result`` of it, or ``none``.

``pump.home`` and ``pump.move`` return at once. If the answer to such a call is lost, ask
``pump.status``: a larger ``command`` than before shows that the pump accepted a command.
``pump.result`` returns ``not_found`` for 0 and for a number above the newest command.

The numbers begin again after a restart of the device. So a program that connects again
compares the number of the start, the first value of ``session`` in ``hello``. If it
changed, the old numbers mean nothing.

A method that ``controls`` returns ``busy`` while another part of the device has a claim.

A movement that a program started stops when the program is gone, see :ref:`gone-program`.
The code is in ``subsys/pump/pump_rpc.c``.

Kconfig options
***************

.. list-table::
   :header-rows: 1

   * - Option
     - Default
     - Function
   * - ``CONFIG_BRIDLE_ASSAY_PUMP``
     - ``n``
     - The pump.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_SHELL``
     - ``y`` with the shell
     - The ``pump`` commands.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_LUA``
     - ``y`` with the script engine
     - The Lua functions.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_RPC``
     - ``y`` with the RPC
     - The methods for a program on the PC.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_THREAD_PRIORITY``
     - ``-2``
     - Priority of the control thread.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_THREAD_STACK_SIZE``
     - ``1024``
     - Stack of the control thread.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_PUBLISHER_PRIORITY``
     - ``14``, with scripts ``13``
     - Priority of the thread that publishes the state. With a shell, the
       default of ``CONFIG_SHELL_THREAD_PRIORITY`` is one level above.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_PUBLISHER_STACK_SIZE``
     - ``1024``
     - Stack of this thread. Listeners run on it.
   * - ``CONFIG_BRIDLE_ASSAY_SYRINGE``
     - ``y`` with its node
     - The emulated syringe.
   * - ``CONFIG_BRIDLE_ASSAY_SYRINGE_SHELL``
     - ``y`` with the shell
     - The ``syringe`` commands.

Devicetree properties
*********************

Node ``tiac,assay-pump``:

.. list-table::
   :header-rows: 1

   * - Property
     - Function
   * - ``stepper``
     - Stepper motion controller of Zephyr.
   * - ``empty-gpios``, ``full-gpios``
     - End switches.
   * - ``syringe-microliter``
     - Volume of the syringe.
   * - ``microsteps-per-milliliter``
     - Steps that move 1 ml.
   * - ``max-flow-rate-microliter-per-second``
     - Highest flow rate.
   * - ``homing-flow-rate-microliter-per-second``
     - Flow rate of homing. Default: the highest rate.
   * - ``switch-distance-microliter``
     - How far outside the volume each switch closes.

The node ``tiac,assay-syringe`` names its pump and the volume at start.

Emulation
*********

The syringe uses the GPIO emulator and the ``gpio-step-dir`` stepper controller
of Zephyr. A board that includes ``bridle-assay/emul-pump.dtsi`` also sets a
counter for ``pump_stepper``.

On ``mps2/an385``, two things in Zephyr need help:

* The node of the timer has no clock, and the driver takes 24 MHz. The board
  runs at 25 MHz. The overlay of the application gives the clock.
* ``counter_start()`` switches the interrupt of the timer off. The pump sets
  the step interval again after each start.

In QEMU (``mps2/an385``) without instruction counting
(``CONFIG_QEMU_ICOUNT=n``, as the application sets it), a busy PC loses step
interrupts, and the pump reports a motor failure. Test the timing on
``native_sim``.

On all boards, a stop while the interrupt of the step timer is pending makes
one step that the stepper controller does not count. The pump stops the
controller again from its control thread.
