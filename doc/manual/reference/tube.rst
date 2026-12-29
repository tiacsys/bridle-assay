.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Emulated tube
#############

The tube is part of the emulation, not of the device. It leads from the
:doc:`syringe <pump>` to the :doc:`fluid detector <measure>`. The C functions are
in the C API reference, see :api:`tube_insert`.

Behavior
********

* A valve at the syringe switches by itself: the syringe draws from a reservoir
  and pushes into the tube. The device cannot control the valve.
* The content of the tube never gets smaller. Drawing does not empty it.
* The syringe pushes liquid only above volume 0. Thus, homing with an empty
  syringe does not change the tube. Homing pushes a rest into the tube.
* If the content is larger than the volume of the tube, the liquid is at the
  detector. After 100 µl more, the detector is full of fluid. The measuring
  reports fluid at 1600 mV, thus approximately 60 µl after the volume of the
  tube.
* The volume of each new tube is up to 5 % more or less than 3 ml. The time of
  the command makes the difference. Thus, the first tube after a start is always
  the same.

A new tube comes only with ``tube new`` or with a restart. A restart of the
device also empties the syringe.

If an assay ended early, the syringe can hold a rest. The next homing pushes it
into the tube, and the detector does not see a rest that is smaller than the
tube. Thus, before the next assay:

#. Use ``pump home``. The command returns at once.
#. Wait until ``pump status`` shows ``activity: idle, homed: yes``.
#. Use ``tube new``.

After a fault of the pump, or if you stop the homing, the volume is not known.
Then a script cannot notice the rest, so do these steps then too.

Use ``tube new`` also after each push that does not come from the script
``full_assay``.

Shell commands
**************

.. list-table::
   :header-rows: 1

   * - Command
     - Result
   * - ``tube new [<ul>]``
     - Inserts a new, empty tube. With a value: exactly this volume up to the
       detector. A tube that is larger than the pushed volume shows what happens
       if no fluid comes. If the pump moves, a hint shows: what it pushes goes
       into the new tube.
   * - ``tube status``
     - Shows what the tube holds, and its volume.

``signals fluid <percent>`` works until the next change that the tube makes at
the detector.

Kconfig options
***************

.. list-table::
   :header-rows: 1

   * - Option
     - Default
     - Function
   * - ``CONFIG_BRIDLE_ASSAY_TUBE``
     - ``y`` with its node
     - The tube.
   * - ``CONFIG_BRIDLE_ASSAY_TUBE_VARIATION_PERCENT``
     - ``5``
     - Variation of the volume of a new tube. ``0`` for tests.
   * - ``CONFIG_BRIDLE_ASSAY_TUBE_SHELL``
     - ``y`` with the shell
     - The ``tube`` commands.

Devicetree
**********

A board includes ``bridle-assay/emul-tube.dtsi`` after ``emul-pump.dtsi`` and
``emul-measure.dtsi``. It also makes the syringe empty at the start. The node
``tiac,assay-tube`` has these properties:

.. list-table::
   :header-rows: 1

   * - Property
     - Default
     - Function
   * - ``syringe``
     -
     - The node of the emulated syringe.
   * - ``volume-microliter``
     - ``3000``
     - Volume of the tube up to the detector.
   * - ``detector-microliter``
     - ``100``
     - Volume that fills the detector.
