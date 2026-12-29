.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

The application
###############

The application is in ``app/``. It writes one log line at start, then ``main()`` returns.
It contains the :doc:`heater <heater>` with its shell commands, its Lua
functions and an emulated heater. The scripts ``heat`` and ``too_hot`` from
``app/scripts/`` are in the firmware.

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
       ``sample.bridle_assay.heater_script`` runs the scripts. The other
       scenarios build without the shell, the engine or a binding.

The repository is a :external+zephyr:doc:`Zephyr module <develop/modules>` with
the name ``bridle-assay``. Its file ``west.yml`` pins Bridle and zdocs to a
commit. Bridle brings Zephyr.
