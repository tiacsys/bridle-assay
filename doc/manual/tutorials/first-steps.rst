.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

First steps
###########

In this tutorial, you make a workspace, then you run the application on your PC
and on an emulated board.

Before you start, install the host tools. Obey the section "Install dependencies" of the
:external+zephyr:ref:`Getting Started Guide <getting_started>` of Zephyr.

Make the workspace
******************

#. Make a Python environment and the workspace:

   .. code-block:: console

      $ python3 -m venv ws-assay/.venv
      $ . ws-assay/.venv/bin/activate
      $ pip install west
      $ west init -m https://github.com/tiacsys/bridle-assay ws-assay
      $ cd ws-assay
      $ west update

#. Install the Python packages and the Zephyr SDK:

   .. code-block:: console

      $ west packages pip --install
      $ west zephyr-export
      $ west sdk install -t arm-zephyr-eabi

Run the application
*******************

#. Build and run for :external+zephyr:doc:`native_sim <boards/native/native_sim/doc/index>`:

   .. code-block:: console

      $ west build -b native_sim bridle-assay/app
      $ west build -t run

   The output contains:

   .. code-block:: console

      *** Booting Zephyr OS build v4.5.0-4075-g9b5d6efcdee5 ***
      [00:00:00.000,000] <inf> bridle_assay: Bridle Assay started

   To stop the application, press ``Ctrl-C``.

#. Build and run for the :external+zephyr:doc:`MPS2 AN385 <boards/arm/mps2/doc/mps2_armv7m>`,
   a Cortex-M3 board that QEMU emulates:

   .. code-block:: console

      $ west build -p -b mps2/an385 bridle-assay/app
      $ west build -t run

   The output contains the same line. To stop QEMU, press ``Ctrl-A``, then ``x``.

Run the tests
*************

.. code-block:: console

   $ west twister -T bridle-assay/app -T bridle-assay/tests -p native_sim -p mps2/an385 --inline-logs
