.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Pump with a script
##################

In this tutorial, a script heats to 37 °C and draws 5 ml at the same time on
your PC. There is no hardware. Use ``native_sim``: in QEMU, a busy PC can make
the pump report a motor failure.

You need a workspace from :doc:`first-steps` and have done
:doc:`heat-with-a-script`.

#. Look at the script ``bridle-assay/app/scripts/dose.lua``. It is in the
   firmware. ``parallel()`` runs both functions at the same time:

   .. literalinclude:: ../../../app/scripts/dose.lua
      :language: lua
      :start-at: local function warm_up
      :end-at: print(

#. Build the application, run it, and open its shell, as in
   :doc:`heat-from-the-shell`:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

#. Start the script and wait for its end. Then ask the emulated syringe what it
   holds:

   .. code-block:: console

      uart:~$ script start dose
      uart:~$ [dose] 36.712	5.0
      script dose: done after 4510 ms, highest memory use 17756 bytes
      uart:~$ syringe status
      volume: 5000 ul, overrun: no

#. Start the script again. While it runs, stop the pump:

   .. code-block:: console

      uart:~$ script start dose
      uart:~$ pump stop
      <wrn> bridle_assay: heater switched off after the script of dose (failed)
      dose:19: pump: somebody else stopped the movement
      script dose: failed after 1000 ms, highest memory use 17796 bytes

   The script does not go on with a wrong volume. ``teardown()`` and the
   application switched the heater off.

#. A volume that does not fit gives an error with the line. Write this script to
   a file ``over.lua``:

   .. code-block:: lua

      pump.home()
      wait_until(pump.finished, { timeout = 60 })
      pump.move(11)

   Stop the application with ``Ctrl-C``, and run the file:

   .. code-block:: console

      $ build/zephyr/zephyr.exe --script=over.lua
      uart connected to pseudotty: /dev/pts/2
      over.lua:3: pump: the volume does not fit, the syringe holds 0.0 of 10.0 ml
      script over.lua: failed
