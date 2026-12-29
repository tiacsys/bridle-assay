.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Heat with a script
##################

In this tutorial, a script heats to 37 °C on your PC. There is no hardware.

You need a workspace from :doc:`first-steps`. If the workspace is older, run
``west update`` first: it fetches Lua.

#. Look at the script ``bridle-assay/app/scripts/heat.lua``. It is in the
   firmware:

   .. literalinclude:: ../../../app/scripts/heat.lua
      :language: lua
      :start-at: function main

#. Build the application, run it, and open its shell, as in
   :doc:`heat-from-the-shell`:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

#. Start the script and wait for its end:

   .. code-block:: console

      uart:~$ script start heat
      [heat] 36.712
      script heat: done after 4510 ms, highest memory use 14236 bytes

   ``heater.set()`` returns at once. ``wait_until()`` waits until the heater
   reached the target.

#. A wrong target gives an error with the line of the script:

   .. code-block:: console

      uart:~$ script start too_hot
      too_hot:6: the target must be from 25.0 to 94.5 C
      script too_hot: failed after 0 ms, highest memory use 12784 bytes

#. A script does not wait for a heater that cannot heat:

   .. code-block:: console

      uart:~$ heater_plant sensor fail
      uart:~$ script start heat
      heat:7: heater: sensor failure
      script heat: failed after 0 ms, highest memory use 14248 bytes

   Repair the sensor with ``heater_plant sensor ok``.

``script stop`` ends a running script and runs its ``teardown()``. ``script
abort`` ends it without ``teardown()``. The application switches the heater
off after both, see :ref:`outputs-off`.

To stop the application, press ``Ctrl-C`` in the first window.

For more on scripts, see the :external+bridle:doc:`documentation of Bridle
<index>`.
