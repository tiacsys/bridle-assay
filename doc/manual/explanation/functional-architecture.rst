.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Functional architecture
#######################

The project has three kinds of parts:

System functions
   They say what the device does: heat, move liquid, measure. Each one will be
   a subsystem in this repository.

Modalities
   They say how you use the functions: invoke, compose, observe, configure.
   They are services from Zephyr and Bridle, such as the
   :external+zephyr:doc:`shell <services/shell/index>` or a script engine.

Bindings
   They connect a function and a modality. Each one is a small file that Kconfig
   switches on or off.

A function does not know its modalities. Thus, you can add or remove a modality
and the function stays the same.

There is no hardware. The device runs on a PC, and the parts below the driver
interface are emulated.

Status
******

The first system function is the heater. To find its parts, read
:doc:`from-the-paper-to-the-code`.
