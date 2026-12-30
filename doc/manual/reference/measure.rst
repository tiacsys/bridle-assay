.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Measuring
#########

The C functions are in the C API reference, see :api:`measure_start`.

Behavior
********

* The service samples one to four channels of one ADC together, every 10 ms. It
  always samples. Thus, the values and the fluid detector work without a
  recording.
* A recording has a fixed duration and ends by itself. The service takes one
  recording at a time. While one runs, it refuses another.
* Each recording has a number. The service remembers 8 recordings, and a running
  one is one of them. ``measure_recording_result()`` tells how a recording ended,
  and how many samples are missing.
* A recording goes to the listeners of ``measure_block_chan`` in blocks of 10
  samples. Nothing is stored in the device.
* The :doc:`telemetry <telemetry>` gets each sample, also without a recording.
* A separate thread publishes the blocks, and the state on ``measure_chan``. A
  listener that blocks does not delay the sampling. If 8 blocks wait, the
  service drops new blocks and counts their samples in ``lost``.
* A slow listener of the blocks also delays the state on ``measure_chan``: up to
  8 blocks go out before a new state.
* A single error of the ADC is a missing sample. If the ADC gives no values for
  100 ms, the service has a fault, and the recording ends as failed. Until then,
  the values and the detector are up to 100 ms old. If the errors continue, the
  service tries again each second. The fault ends with the next values.

Time
****

The time of a sample is in microseconds since the start of the device. The
service takes it right before it reads the ADC. The error is at most 1 ms.

A block has the time of its first sample, the period, and the place of its first
sample in the recording. Sample *n* has the time of the block plus *n* periods.

* A sample that is more than 1 ms off this time starts a new block with its true
  time.
* If a sample is missing, the next one starts a new block. The place of its first
  sample jumps. ``missed`` counts the missing samples. The recording does not
  get longer.
* If a read of the ADC takes more than 1 ms, the time of the sample is not known.
  The sample counts as missing in the recording. The values and the detector
  still use it.

Fluid detector
**************

One channel is the fluid detector. It changes to "fluid" at the threshold
``fluid-on-millivolt`` and above. It changes back at the lower threshold
``fluid-off-millivolt`` and below. Thus, a noisy signal that crosses the
thresholds gives one change.

.. warning::

   If the noise from peak to peak is larger than the distance of the thresholds,
   the detector can change several times.

``fluid_us`` in the state is the time of the sample that made the change. During
a fault, ``fluid`` is the last known state.

Limits
******

* Values are whole millivolts, from -32768 to 32767.
* The voltage of the detector must be higher with fluid. If the ADC cannot reach
  the upper threshold, the service does not start. The log tells it.
* The service needs ticks of 1 ms or less. It sets
  ``CONFIG_SYS_CLOCK_TICKS_PER_SEC`` to 10000 by default.
* Interrupts and threads with a higher priority can delay a sample. The delay
  shows as a new block or as a missing sample.
* In QEMU without instruction counting (``CONFIG_QEMU_ICOUNT=n``, as the
  application sets it), samples can be missing on a busy PC.

Shell commands
**************

.. list-table::
   :header-rows: 1

   * - Command
     - Result
   * - ``measure start <seconds>``
     - Starts a recording, from 1 to 86400 seconds.
   * - ``measure stop``
     - Stops the recording.
   * - ``measure status``
     - Shows the last recording, ``samples``, ``missed``, ``lost``, ``fluid``,
       ``fault``, and the newest value of each channel.
   * - ``signals fluid <percent>``
     - Emulation only: how much fluid is at the detector, from 0 to 100.
   * - ``signals adc fail``, ``signals adc ok``
     - Emulation only: makes the ADC fail, or repairs it.

Lua functions
*************

A script has the table ``measure``. Durations are in seconds, values in
millivolts.

.. list-table::
   :header-rows: 1

   * - Function
     - Result
   * - ``measure.start(seconds)``
     - Starts a recording and returns at once, from 0.01 to 86400 seconds.
   * - ``measure.stop()``
     - Stops the recording, also one of somebody else.
   * - ``measure.finished()``
     - ``true`` if the last recording of this script ran to its end, or if this
       script stopped it. ``false`` while it runs.
   * - ``measure.recording()``
     - ``true`` while a recording runs, also one of somebody else.
   * - ``measure.missed()``
     - Number of missing samples in this recording so far.
   * - ``measure.fluid()``
     - ``true`` if the detector sees fluid.
   * - ``measure.value(name)``
     - Newest value of a channel, for example ``measure.value("fluid")``.

``fluid()`` and ``value()`` need no recording. They raise an error if the ADC
gives no samples.

``wait_until(measure.fluid)`` and ``wait_until(measure.finished)`` continue soon
after the change.

``finished()`` and ``missed()`` are about the last recording that this script
started. They raise an error if:

* the script started no recording. Each script starts without one,
* somebody else stopped the recording,
* the ADC gave no samples, so the recording failed,
* the service forgot the result, after 8 more recordings, before the script
  asked.

If the script did not ask, the next ``start()`` raises this error, once. After
``measure.stop()`` of the script itself, ``finished()`` is ``true``.

A recording with missing samples still finishes. If each sample counts, check
``missed()``. It counts the samples that the service did not take in time, or that
the ADC did not give. It does not count samples that a slow listener did not get:
the command ``measure status`` shows them as ``lost``.

If a script does not end as ``done``, the application stops the recording, see
:ref:`outputs-off`.

.. _measure-methods:

Methods for a program on the PC
*******************************

With :doc:`the RPC <../tutorials/operate-from-a-program>`, a program calls these methods.

.. list-table::
   :header-rows: 1
   :widths: 25 10 65

   * - Method
     - Claim
     - Parameters and result
   * - ``measure.start``
     - controls
     - ``duration``: 0.01 to 86400 s. Result: ``recording``, the number of this recording.
       Errors: a recording runs, a fault.
   * - ``measure.stop``
     - controls
     - None.
   * - ``measure.result``
     - reads
     - ``recording``: a number. Result: ``result`` is ``running``, ``finished``,
       ``stopped``, ``failed`` or ``replaced``, ``missed`` is the number of missing
       samples, and ``latest`` is the number of the newest recording. The service
       remembers 8 recordings.
   * - ``measure.value``
     - reads
     - ``channel``: a name, for example ``signal-a``. Result: ``value`` in mV.
   * - ``measure.channel``
     - reads
     - ``index``: from 0. Result: ``name``. The error ``not_found`` ends the list.
   * - ``measure.status``
     - reads
     - ``activity`` (``idle``, ``recording``), ``fault``, ``fluid``, ``fluid_time`` (s since the
       start of the device, 0: no change),
       ``recording``, ``ended``, ``result``, ``samples``, ``missed`` and ``lost``.

A method that ``controls`` returns ``busy`` while another part of the device has a claim.

``measure.result`` returns ``not_found`` for 0 and for a number above the newest
recording.

The numbers begin again after a restart of the device. So a program that connects again
compares the number of the start, the first value of ``session`` in ``hello``. If it
changed, the old numbers mean nothing.

The samples of a recording do not come over these methods, but with the
:doc:`telemetry <telemetry>`. A recording has no output, so it goes on when the program is
gone. The code is in ``subsys/measure/measure_rpc.c``.

Kconfig options
***************

.. list-table::
   :header-rows: 1

   * - Option
     - Default
     - Function
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE``
     - ``n``
     - The measuring service.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_SHELL``
     - ``y`` with the shell
     - The ``measure`` commands.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_LUA``
     - ``y`` with the script engine
     - The Lua functions.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_TELEMETRY``
     - ``y`` with the telemetry
     - All samples and the states go to the :doc:`telemetry <telemetry>`.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_RPC``
     - ``y`` with the RPC
     - The methods for a program on the PC.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS``
     - ``10``
     - Time between two samples.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_SAMPLES``
     - ``10``
     - Samples in a full block.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_QUEUE``
     - ``8``
     - Blocks that can wait for slow listeners.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_THREAD_PRIORITY``
     - ``-3``
     - Priority of the sampling thread, above the heater and the pump.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_THREAD_STACK_SIZE``
     - ``1024``
     - Stack of the sampling thread.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_PUBLISHER_PRIORITY``
     - ``14``, with scripts ``13``
     - Priority of the thread that publishes. With a shell, the default of
       ``CONFIG_SHELL_THREAD_PRIORITY`` is one level above.
   * - ``CONFIG_BRIDLE_ASSAY_MEASURE_PUBLISHER_STACK_SIZE``
     - ``1024``
     - Stack of this thread. Listeners run on it.
   * - ``CONFIG_BRIDLE_ASSAY_SIGNALS``
     - ``y`` with its node
     - The emulated signals.
   * - ``CONFIG_BRIDLE_ASSAY_SIGNALS_SHELL``
     - ``y`` with the shell
     - The ``signals`` commands.

Devicetree properties
*********************

Node ``tiac,assay-measure``:

.. list-table::
   :header-rows: 1

   * - Property
     - Function
   * - ``io-channels``
     - One to four different channels of the same ADC, with the same resolution.
   * - ``io-channel-names``
     - Name of each channel.
   * - ``fluid-channel``
     - Place of the detector in ``io-channels``, from 0.
   * - ``fluid-on-millivolt``, ``fluid-off-millivolt``
     - The two thresholds of the detector.

Node ``tiac,assay-signals``, for the emulation:

.. list-table::
   :header-rows: 1

   * - Property
     - Default
     - Function
   * - ``measure``
     -
     - The node of the measuring service.
   * - ``dry-millivolt``, ``wet-millivolt``
     - ``400``, ``2400``
     - Voltage of the detector without fluid and full of fluid.
   * - ``noise-millivolt``
     - ``50``
     - The noise is from minus this value to plus this value.
   * - ``noise-seed``
     - ``1``
     - Start of the noise. The same seed gives the same noise.

Emulation
*********

The signals use the ADC emulator of Zephyr, on ``native_sim`` and on
``mps2/an385``. A board includes ``bridle-assay/emul-measure.dtsi``. A model of
the liquid can call :api:`signals_set_fluid`.
