.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

From the paper to the code
##########################

The project shows a method from the paper "Die Brücke schlagen – Funktionale
Architekturen souverän mit Zephyr umsetzen" by Tobias Kästner and Ulrich Becker
(2025). The method separates the *system functions* of a device from the
*modalities* that use them. A *binding* connects one system function and one
modality.

In this method, a binding is a small C file. It is not a devicetree binding,
which describes the properties of a devicetree node (``dts/bindings/``).

This page shows where you find each part.

System functions
****************

.. list-table::
   :header-rows: 1

   * - System function
     - Files
     - Does not know
   * - Heat
     - ``subsys/heater/heater.c``, ``include/bridle_assay/heater.h``
     - The shell, scripts, the emulation
   * - Pump
     - ``subsys/pump/pump.c``, ``include/bridle_assay/pump.h``
     - The shell, scripts, the emulation
   * - Measure
     - ``subsys/measure/measure.c``, ``include/bridle_assay/measure.h``
     - The shell, scripts, the emulation

The heater uses only the sensor API and the GPIO API of Zephyr. Its devicetree
node selects the sensor and the output. The pump uses the stepper API and the
GPIO API, and measuring uses the ADC API. Thus, real hardware needs a different devicetree, and no different
code.

Modalities and bindings
***********************

*Invoke* means that a person or a program starts a system function. *Observe*
means that a person or a program reads its state and follows the changes.

.. list-table::
   :header-rows: 1

   * - Modality
     - Service
     - Binding to the heater
     - Kconfig option
   * - Invoke
     - :external+zephyr:doc:`Zephyr shell <services/shell/index>`
     - ``subsys/heater/heater_shell.c``
     - ``CONFIG_BRIDLE_ASSAY_HEATER_SHELL``
   * - Invoke and compose
     - :external+bridle:doc:`Script engine <index>` of Bridle
     - ``subsys/heater/heater_lua.c``
     - ``CONFIG_BRIDLE_ASSAY_HEATER_LUA``
   * - Observe
     - :external+zephyr:doc:`zbus <services/zbus/index>`
     - The script binding listens to ``heater_chan``, so that a waiting script
       continues.
     -

The pump has the same parts: ``subsys/pump/pump_shell.c``
(``CONFIG_BRIDLE_ASSAY_PUMP_SHELL``), ``subsys/pump/pump_lua.c``
(``CONFIG_BRIDLE_ASSAY_PUMP_LUA``) and ``pump_chan``.
Measuring has ``subsys/measure/measure_shell.c``
(``CONFIG_BRIDLE_ASSAY_MEASURE_SHELL``), ``subsys/measure/measure_lua.c``
(``CONFIG_BRIDLE_ASSAY_MEASURE_LUA``) and ``measure_chan``. A second channel,
``measure_block_chan``, has the samples.

To remove a modality, switch its binding off. The system function does not
change.

One table for each system function
==================================

The paper shows a binding that registers single functions, one after the other
(slide 26 of the talk). Here, each system function has one table of functions
for the script engine:

.. literalinclude:: ../../../subsys/heater/heater_lua.c
   :language: c
   :start-at: static const luaL_Reg heater_funcs
   :end-at: SCRIPT_LUA_LIB_DEFINE

A script then calls ``heater.set()``, and ``pump.stop()`` and ``heater.off()``
live side by side without a clash. As in the paper, the binding knows the system function
and the modality, and neither of them calls the binding.

Still, scripts changed the heater itself:

* It keeps why a fault switched it off. A script sees a state only when it looks,
  and a short fault was lost.
* Its Kconfig sets the priority of its publisher and of the shell, depending on
  the script engine.

The pump needed only the priorities: its command numbers tell a script binding
which command is its own.

The emulation
*************

The emulation replaces the hardware, below the driver interface of Zephyr. It is
not a system function.

.. list-table::
   :header-rows: 1

   * - Part
     - Files
   * - Heating element
     - The GPIO emulator of Zephyr
   * - Temperature sensor
     - The generic sensor emulator of Zephyr
   * - Thermal model
     - ``drivers/emul/heater_plant.c``
   * - Commands to make the sensor fail
     - ``drivers/emul/heater_plant_shell.c``
   * - Motor and end switches
     - The GPIO emulator and the stepper controller of Zephyr
   * - Syringe
     - ``drivers/emul/syringe.c``, commands in ``syringe_shell.c``
   * - ADC
     - The ADC emulator of Zephyr
   * - Analog signals
     - ``drivers/emul/signals.c``, commands in ``signals_shell.c``
   * - Valve and tube
     - ``drivers/emul/tube.c``, commands in ``tube_shell.c``
   * - Devicetree
     - ``emul-heater.dtsi``, ``emul-pump.dtsi``, ``emul-measure.dtsi`` and
       ``emul-tube.dtsi`` in ``dts/bridle-assay/``. A board without the hardware includes them, for example in ``app/boards/native_sim.overlay``.
