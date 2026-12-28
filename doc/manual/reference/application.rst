.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

The application
###############

The application is in ``app/``. It writes one log line at start, then ``main()`` returns.
It contains the heater system function with an emulated heater.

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
   * - Test
     - ``sample.bridle_assay.boot`` in ``app/sample.yaml``. It passes if the
       log line shows.

The repository is a :external+zephyr:doc:`Zephyr module <develop/modules>` with
the name ``bridle-assay``. Its file ``west.yml`` pins Bridle and zdocs to a
commit. Bridle brings Zephyr.
