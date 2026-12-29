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
       ``pump_shell`` uses the ``pump`` and the ``measure`` commands. The other scenarios build
       without the shell, the engine or a binding.

The repository is a :external+zephyr:doc:`Zephyr module <develop/modules>` with
the name ``bridle-assay``. Its file ``west.yml`` pins Bridle and zdocs to a
commit. Bridle brings Zephyr.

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
