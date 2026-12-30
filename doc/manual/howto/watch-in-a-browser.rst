.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Watch an assay in a browser
###########################

The live view shows the temperature, the volume and the states while a script
runs. It works on ``native_sim``. Only programs on the same PC can connect.

The live view is off by default, because each program with it uses the port 8080 of
the PC. Two programs at the same time, for example in the tests, need two ports.

#. Build the application with the live view, and run it in real time:

   .. code-block:: console

      $ west build -p -b native_sim/native/64 bridle-assay/app -- \
            -DEXTRA_CONF_FILE=live-view.conf
      $ build/zephyr/zephyr.exe --rt
      uart connected to pseudotty: /dev/pts/2

#. Open http://localhost:8080 in a browser. The page shows ``Connected``.

#. In a second window, open the shell with the name that you see. Start the
   assay:

   .. code-block:: console

      $ screen /dev/pts/2
      uart:~$ script start assay

The page shows how the block warms up and how the pump moves. A vertical line is
the change of a state. After approximately 31 seconds, the shell shows
``script assay: done``.

The page also shows the heap for scripts, the CPU load and the system heap. On
``native_sim``, the CPU load is about 0 % for this script, because it mostly
waits. A long calculation in a script counts, C code does not.

If another program uses the port, the console shows this message again and again:

.. code-block:: console

   net_http_server: bind: 98

Then the browser shows the data of the first program. Stop the first program, or
build with another port, for example with
``-DCONFIG_TELEMETRY_WEBSOCKET_PORT=8082``. Open the page with this port.

The page is a part of Bridle. The page "Live view in the browser" in the manual
of Bridle describes it. The :doc:`reference <../reference/telemetry>` lists all
curves and states.
