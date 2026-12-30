.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Telemetry
#########

The heater, the pump and the measuring publish what they do on one time axis. They use the
telemetry service of Bridle (``CONFIG_TELEMETRY``), which the application
switches on. The application also reports the CPU load and the memory, with two
groups of Bridle. A reader gets the data as messages in CBOR. The page "Telemetry
service" in the manual of Bridle describes the service and the messages.

On ``native_sim``, you can :doc:`watch the data in a browser
<../howto/watch-in-a-browser>`. Without a reader, the service keeps only the last
states.

Samples
*******

.. list-table::
   :header-rows: 1

   * - Group
     - Channel
     - When
   * - ``heater``
     - ``temperature`` in °C
     - After each measurement: 10 times in a second. A command causes one more
       measurement.
   * -
     - ``element``: 1 if the heating element has power, or 0
     - Together with the temperature.
   * - ``pump``
     - ``volume`` in ml
     - While the pump moves a volume: 50 times in a second, and at the start
       and at the end. After homing: one sample.
   * - ``measure``
     - Each channel of the ADC in mV, with its name from the devicetree
     - All the time: 100 times in a second, also without a recording
   * - ``kernel``
     - ``cpu load`` in %
     - Once in a second, while a reader is connected.
   * -
     - ``heap used`` and ``heap peak`` of the system heap, in bytes
     - Together with the CPU load. Only the firmware with the live view has a
       system heap. It stays at 0 here.
   * - ``script``
     - ``heap used`` and ``heap peak`` of the running script, or of the last one,
       in bytes
     - Once in a second, while a reader is connected.

On ``native_sim``, the CPU load is about 0 % for the scripts of the application,
because they mostly wait. A long calculation in a script counts. C code does not
count: the simulated time stands still while it runs. Thus the application shows
no real values today. That needs a board with a network.

During a failure of the sensor or of the ADC and during homing, the value is not
known. Then the curve has a gap.

If the element goes off without a measurement, there is one more sample at this
time. It has the old temperature and 0 for the element. This happens at a sensor
failure and at ``heater_off()``. Thus the element is off in the gap after a sensor
failure.

If the sensor does not return, the curve ends without a fault. The element then
keeps its last value until ``heater_off()``.

A reader that connects after a sensor failure, or that lost data at this time,
gets no sample with 0 for the element. Then the state ``off`` tells that the
element is off. If the sensor does not return, a new reader gets ``heating`` and no
curve. It cannot know if the element has power.

After ``heater_off()``, two samples of the heater can have the same time. Rarely,
the second one is up to 1 ms earlier. A program that reads a recording must
accept this.

While the pump stands still, it publishes no samples. Thus its curve has a gap
between two moves too. In this time, the volume is the last value of the curve.
After a fault, the curve ends at the volume where the pump stopped.

States
******

Each change of a state is an event. A new reader gets the last value of each
state first.

The times of the events are not always in order. A change of ``fluid`` has the time
of its sample. A command that comes while the ADC reads this sample has a later
time, but its event comes first.

.. list-table::
   :header-rows: 1

   * - Source
     - State
     - Values
   * - ``heater``
     - ``state``
     - ``off``, ``heating``, ``holding``
   * -
     - ``target``
     - Temperature in °C, or null if the heater is off
   * -
     - ``fault``
     - ``none``, ``sensor failure``, ``above the limit``,
       ``device not ready``
   * - ``pump``
     - ``state``
     - ``idle``, ``homing``, ``moving``
   * -
     - ``homed``
     - true if the pump knows the position
   * -
     - ``fault``
     - ``none``, ``end switch``, ``homing failed``, ``motor failure``,
       ``device not ready``
   * - ``measure``
     - ``recording``
     - true during a recording. The samples between its start and its end are
       the samples of the recording. If ``measure stop`` comes while the ADC
       reads, the curve has one sample more.
   * -
     - ``fluid``
     - true if the detector sees fluid. A change has the time of its sample.
   * -
     - ``fault``
     - ``none``, ``ADC failure``, ``device not ready``

How it works
************

The heater, the pump and the measuring do not know the telemetry. They call an
observer, for example in ``heater_observer.h``, at the time of each change.
``heater_telemetry.c``, ``pump_telemetry.c`` and ``measure_telemetry.c`` are
these observers.

The zbus channels are not sufficient for this. Their messages come from a
thread of low priority, so they are late. States can be missing, a constant
temperature gives no message, and the signals come only during a recording.

The observer runs while the service holds its lock. It never waits,
also if the reader of the telemetry hangs. Thus the control makes the same
decisions as before.

The cost is time. The functions lock the interrupts, and the telemetry makes this
time longer. These are the largest of 20 values on the emulated ``mps2/an385``:

.. list-table::
   :header-rows: 1

   * - Function
     - Without telemetry
     - Without a reader
     - With a reader
   * - ``heater_set()``
     - 135 µs
     - 241 µs
     - 300 µs
   * - ``heater_off()``
     - 127 µs
     - 144 µs
     - 377 µs
   * - ``pump_move()``
     - 500 µs
     - 509 µs
     - 620 µs
   * - ``pump_stop()``
     - 144 µs
     - 261 µs
     - 365 µs

Thus a step of the motor can come approximately 0.3 ms late. This value is
calculated, not measured.

Kconfig options
***************

.. list-table::
   :header-rows: 1

   * - Option
     - Default
     - Function
   * - ``CONFIG_BRIDLE_ASSAY_HEATER_TELEMETRY``
     - ``y`` with the telemetry
     - The heater publishes its data.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_TELEMETRY``
     - ``y`` with the telemetry
     - The pump publishes its data.
   * - ``CONFIG_BRIDLE_ASSAY_PUMP_TELEMETRY_PERIOD_MS``
     - ``20``
     - Time between two samples of the volume, in milliseconds.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_TELEMETRY``
     - ``y`` with the telemetry
     - The measuring publishes its data. The time between two samples is
       ``CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS``.
   * - ``CONFIG_TELEMETRY_KERNEL``
     - ``y`` with the telemetry
     - The group ``kernel``. An option of Bridle.
   * - ``CONFIG_SCRIPT_TELEMETRY_MEMORY``
     - ``y`` with the telemetry and the script engine
     - The group ``script``. An option of Bridle.

Without the options of the heater, the pump and the measuring, these three services call no observer. They work in the same
way.
