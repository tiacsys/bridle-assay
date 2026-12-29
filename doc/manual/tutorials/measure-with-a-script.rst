.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Measure with a script
#####################

In this tutorial, a script records analog signals for one minute, and another
one waits for fluid. There is no hardware: the signals are emulated.

You need a workspace from :doc:`first-steps` and have done
:doc:`measure-from-the-shell`.

#. Look at the script ``bridle-assay/app/scripts/record.lua``:

   .. literalinclude:: ../../../app/scripts/record.lua
      :language: lua
      :start-at: function main
      :end-before: -- Also after

   ``measure.start()`` returns at once. The script waits with ``wait_until()``.

#. Build the application, and run the script. The simulated minute takes less
   than a second:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ build/zephyr/zephyr.exe --script=bridle-assay/app/scripts/record.lua
      uart connected to pseudotty: /dev/pts/2
      fluid: false
      recorded, missing samples: 0
      script record.lua: done

#. Write this script to a file ``wet.lua``:

   .. code-block:: lua

      wait_until(measure.fluid, { timeout = 30 })
      print("fluid at " .. measure.value("fluid") .. " mV")

#. Run it. Nobody brings fluid, so the script fails:

   .. code-block:: console

      $ build/zephyr/zephyr.exe --script=wet.lua
      uart connected to pseudotty: /dev/pts/2
      wet.lua:1: timeout after 30 s
      script wet.lua: failed

#. Run it again in real time, with ``--rt``:

   .. code-block:: console

      $ build/zephyr/zephyr.exe --script=wet.lua --rt
      uart connected to pseudotty: /dev/pts/2

#. In a second window, open the shell with the name that you see. Bring the
   fluid within 30 seconds:

   .. code-block:: console

      $ screen /dev/pts/2
      uart:~$ signals fluid 100

   The script continues at once. The first window shows:

   .. code-block:: console

      fluid at 2358 mV
      script wet.lua: done
