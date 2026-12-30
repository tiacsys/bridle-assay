.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

The application
###############

The application is in ``app/``. It writes one log line at start, then ``main()`` returns.
It contains the :doc:`heater <heater>`, the :doc:`syringe pump <pump>` and
:doc:`measuring <measure>`, with their shell commands, their Lua functions and
emulated hardware. A :doc:`tube <tube>` leads from the syringe to the fluid
detector. The scripts
``assay``, ``dose``, ``full_assay``, ``heat``, ``record`` and ``too_hot`` from ``app/scripts/`` are in the
firmware. The shell has the prompt ``script repl``, only for development
(``CONFIG_SCRIPT_REPL``). The heater, the pump and the measuring publish their data, see
:doc:`telemetry <telemetry>`. On ``native_sim`` the application also
:doc:`runs a script from a file <../howto/test-a-script-on-the-pc>`.

A tick of the kernel is 0.1 ms in the whole application, because the measuring and the
telemetry need exact times.

.. list-table::
   :header-rows: 1

   * - Item
     - Value
   * - Targets
     - ``native_sim``, ``native_sim/native/64``, ``mps2/an385``
   * - Log module
     - ``bridle_assay``
   * - Log level
     - ``CONFIG_BRIDLE_ASSAY_LOG_LEVEL``, see the
       :external+zephyr:doc:`logging documentation <services/logging/index>`
   * - Tests
     - In ``app/sample.yaml``: ``sample.bridle_assay.boot`` passes if the log line
       shows. ``sample.bridle_assay.heater_shell`` uses the ``heater`` commands.
       ``sample.bridle_assay.heater_script`` runs the scripts and the assay.
       ``no_heater_shell`` runs scripts from files.
       ``pump_shell`` uses the ``pump`` and the ``measure`` commands. ``rpc`` runs the program
       of the :doc:`tutorial <../tutorials/operate-from-a-program>`. The other scenarios build
       without the shell, the engine or a binding.

The repository is a :external+zephyr:doc:`Zephyr module <develop/modules>` with
the name ``bridle-assay``. Its file ``west.yml`` pins Bridle and zdocs to a
commit. Bridle brings Zephyr.

.. _assay-parameters:

Parameters of the scripts
*************************

``assay`` and ``full_assay`` declare parameters. A start can give other values, for example
``script start assay volume=2 incubate=30``. The defaults give the runs of the tutorials.

.. list-table::
   :header-rows: 1
   :widths: 20 20 25 35

   * - Parameter
     - Default
     - Range
     - Meaning
   * - ``warm``
     - 37 °C
     - 30 to 90 °C
     - Temperature of the block
   * - ``cold``
     - 30 °C
     - 22 to 60 °C
     - The script cools down below this
   * - ``volume``
     - 5 ml
     - ``assay``: 0.1 to 10 ml. ``full_assay``: 3.5 to 10 ml.
     - Liquid to add, or to push at most
   * - ``incubate``
     - 10 s
     - 1 to 3600 s
     - ``assay`` only
   * - ``rate``
     - 0.5 ml/s
     - 0.2 to 2 ml/s
     - ``full_assay`` only: flow rate of the push
   * - ``record``
     - 60 s
     - 1 to 3600 s
     - ``full_assay`` only

The limits fit the emulated parts: the syringe holds 10 ml, and the tube up to the detector
holds about 3 ml. A script can only declare numbers, so another devicetree needs other
limits.

``warm`` ends at 90 °C, although the heater accepts 94.5 °C. Near that temperature, the
emulated block leaves the tolerance of the target from time to time. Then
``heater.reached()`` is false, and ``full_assay`` fails in the recording.

.. _outputs-off:

When the application switches outputs off
*****************************************

.. list-table::
   :header-rows: 1

   * - End
     - Heater and pump
   * - ``done``
     - Stay as the script left them.
   * - ``failed``, ``stopped``, ``aborted``
     - Heater off, pump stopped. Also if ``teardown()`` failed or took too long.
   * - A prompt (``script repl``), also if it ended as ``done``
     - Heater off, pump stopped.

An error ends ``teardown()`` too: if ``pump.stop()`` or ``heater.off()`` fails
there, the lines after it do not run. The application then switches off each
output on its own.

While no script runs, the ``heater`` and ``pump`` commands of the shell work as
usual. But a script that does not end as ``done``, and each prompt, also switch
off what such a command started before. The file
is ``app/src/outputs_off.c``. It uses the report of the script engine, so the
heater and the pump do not know about scripts. In the same
cases, the application also stops a recording, so that the next script can start
one. A script that hangs keeps them on
until you stop or abort it. The heater still holds its limit, see
:ref:`heater-limit`.

The application switches off in the thread of the script engine, which has the
lowest priority. A busy thread of a higher priority delays this, also after
``script abort``.

.. _gone-program:

When a program on the PC is gone
********************************

A program that :doc:`operates the device <../tutorials/operate-from-a-program>` can be gone:
it says goodbye, it starts a new session, or the device gets no message from it for 5 s (by
default). A closed connection does not count at once, because the program can connect again
and go on with its session. Then the device switches off what the program switched on
directly:

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - The program did this
     - At the end of its session
   * - ``heater.set``
     - The heater goes off at once, also with an open prompt (``script repl``): a prompt
       can stay open without any end.
   * - ``heater.set``, and a script runs, for example one from the shell
     - The heater goes off when the script ends, also after ``done``: the script can use
       the heat until then. A script that never ends keeps the heater on, until somebody
       stops it or switches the heater off.
   * - ``heater.set``, then ``heater set`` of the shell or ``heater.set()`` of a script
     - The heater stays as the shell or the script set it.
   * - ``pump.home`` or ``pump.move`` that still runs
     - The pump stops at once, also during a script. A stopped homing leaves the pump
       not homed.
   * - A later command of the shell or of a script
     - The pump goes on.
   * - ``measure.start``
     - The recording goes on.
   * - ``script.start``
     - The script gets a stop, and an abort if it does not end in 12 s
       (``CONFIG_SCRIPT_RPC_ABORT_TIMEOUT_MS``). Then the application switches off as after
       each script that did not end as ``done``. A script from the shell goes on.

Who switches off what after a script:

* The RPC binding of the heater (``heater_rpc.c``) switches off only the setting of a
  program that is gone.
* The application (``outputs_off.c``) switches off heater, pump and recording after a
  script that did not end as ``done``, and after each prompt, see :ref:`outputs-off`.
* The script itself decides what stays on after ``done``.

A new session of a program does not take over the setting of the old one. Only a new
``heater.set`` does.

Options of ``zephyr.exe``
*************************

With the script engine on ``native_sim``
(``CONFIG_BRIDLE_ASSAY_SCRIPT_FILE``):

.. list-table::
   :header-rows: 1

   * - Option
     - Function
   * - ``--script=<file>``
     - Runs the script of the file, then ends. The file can be up to 1 MiB.
   * - ``--script-timeout=<seconds>``
     - Time limit in PC time. Default: ``60``, no limit: ``0``.

Write ``=`` between the option and its value. Quote a path with spaces:
``"--script=my scripts/a.lua"``.

.. _script-exit-codes:

.. list-table::
   :header-rows: 1

   * - Exit code
     - End of the script
   * - ``0``
     - Done. Also an empty file.
   * - ``1``
     - Failed: an error, also a syntax error. Also a wrong option, or output
       that cannot be written.
   * - ``2``
     - The file cannot be read.
   * - ``3``
     - Stopped with ``script stop``.
   * - ``4``
     - Aborted with ``script abort``, or ``teardown()`` took too long.
   * - ``5``
     - The time limit of ``--script-timeout``, or the simulation ended before
       the script, for example with ``--stop_at``.
   * - ``128`` + number
     - A signal, for example ``130`` for ``Ctrl-C``. ``teardown()`` does not
       run.
