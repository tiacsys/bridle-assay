.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Heat from the shell
###################

In this tutorial, you heat to 37 °C on your PC. There is no hardware: the heater
is emulated.

You need a workspace from :doc:`first-steps`.

#. Build the application and run it:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

   The program prints the name of a pseudo terminal, for example:

   .. code-block:: console

      uart connected to pseudotty: /dev/pts/3

#. Open this terminal in a second window, with the name that you see:

   .. code-block:: console

      $ screen /dev/pts/3

   You can use a different terminal program. Press :kbd:`Enter` to get the prompt
   ``uart:~$``.

#. Set the target, then read the state:

   .. code-block:: console

      uart:~$ heater set 37
      uart:~$ heater status
      on: yes, temperature: 20.558 C, target: 37.000 C, reached: no, fault: none

#. Wait some seconds, then read the state again:

   .. code-block:: console

      uart:~$ heater status
      on: yes, temperature: 36.987 C, target: 37.000 C, reached: yes, fault: none

#. Set a target above the limit:

   .. code-block:: console

      uart:~$ heater set 120
      Refused: the target must be from 25.000 C to 94.500 C

#. Make the emulated sensor fail. The heater switches off:

   .. code-block:: console

      uart:~$ heater_plant sensor fail
      [00:00:27.390,000] <err> heater: sensor failure, heater off
      uart:~$ heater status
      on: no, temperature: 36.942 C, target: 37.000 C, reached: no, fault: sensor failure
      uart:~$ heater set 37
      Refused: fault: sensor failure

#. Repair the sensor. The heater stays off until you set a target:

   .. code-block:: console

      uart:~$ heater_plant sensor ok


To stop the application, press ``Ctrl-C`` in the first window.

Heat on the Cortex-M3 board
***************************

On the emulated board, the shell is in the same window as the program.

#. Build the application for the board and run it:

   .. code-block:: console

      $ west build -p -b mps2/an385 bridle-assay/app
      $ west build -t run

#. Set the target, then wait some seconds and read the state:

   .. code-block:: console

      uart:~$ heater set 37
      uart:~$ heater status
      on: yes, temperature: 36.897 C, target: 37.000 C, reached: yes, fault: none

#. To stop QEMU, press ``Ctrl-A``, then ``x``.
