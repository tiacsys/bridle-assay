.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

The application
###############

The application is in ``app/``. It writes one log line at start, then ``main()`` returns.
It contains the :doc:`heater <heater>` with its shell commands, its Lua
functions and an emulated heater. The scripts ``heat`` and ``too_hot`` from
``app/scripts/`` are in the firmware. On ``native_sim`` it also
:doc:`runs a script from a file <../howto/test-a-script-on-the-pc>`.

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
       ``sample.bridle_assay.heater_script`` runs the scripts, also from files.
       The other scenarios build without the shell, the engine or a binding.

The repository is a :external+zephyr:doc:`Zephyr module <develop/modules>` with
the name ``bridle-assay``. Its file ``west.yml`` pins Bridle and zdocs to a
commit. Bridle brings Zephyr.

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
