.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Pump from the shell
###################

In this tutorial, you move 5 ml with a syringe pump on your PC. There is no
hardware: the pump is emulated.

You need a workspace from :doc:`first-steps`.

#. Build the application, run it, and open its shell, as in
   :doc:`heat-from-the-shell`:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

#. The pump does not know where the plunger is. Find the empty end:

   .. code-block:: console

      uart:~$ pump home

#. Wait some seconds. Then draw 5 ml into the syringe:

   .. code-block:: console

      uart:~$ pump move 5000

   Volumes are in microlitres.

#. After three seconds, read the state:

   .. code-block:: console

      uart:~$ pump status
      activity: idle, homed: yes, finished: yes, volume: 5000 ul, moved: 5000 ul, fault: none

#. Compare with the emulated syringe, which counts the motor steps on its own:

   .. code-block:: console

      uart:~$ syringe status
      volume: 5000 ul, overrun: no

#. Push the liquid out, slowly, and stop after some seconds:

   .. code-block:: console

      uart:~$ pump move -5000 500
      uart:~$ pump stop
      uart:~$ pump status
      activity: idle, homed: yes, finished: no, volume: 3495 ul, moved: -1505 ul, fault: none

#. Move the full switch into the travel, and draw again. The switch stops the
   pump:

   .. code-block:: console

      uart:~$ syringe switches -100 4000
      uart:~$ pump move 5000
      [00:00:16.041,651] <err> pump: end switch, pump stopped
      uart:~$ pump status
      activity: idle, homed: no, finished: no, volume: 4000 ul, moved: 505 ul, fault: end switch

#. Repair the switch. Homing clears the fault:

   .. code-block:: console

      uart:~$ syringe switches
      uart:~$ pump home

To stop the application, press ``Ctrl-C`` in the first window.
