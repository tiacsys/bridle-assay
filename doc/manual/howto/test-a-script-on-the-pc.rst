.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Test a script on the PC
#######################

The application for ``native_sim`` can run a script from a file of your PC. You
do not build it again for each change of the script.

#. Build the application once:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app

#. Run a script. Write ``=`` between ``--script`` and the file:

   .. code-block:: console

      $ build/zephyr/zephyr.exe --script=bridle-assay/app/scripts/heat.lua
      uart connected to pseudotty: /dev/pts/2
      36.712
      script heat.lua: done
      $ echo $?
      0

The process ends with the script. The :ref:`exit code <script-exit-codes>` tells
how it ended. It is ``0`` only if the script is done.

Output
******

``print()`` goes to stdout. Errors and the result go to stderr, with the name of
the file and the line:

.. code-block:: console

   $ build/zephyr/zephyr.exe --script=bridle-assay/app/scripts/too_hot.lua
   uart connected to pseudotty: /dev/pts/2
   too_hot.lua:6: the target must be from 25.0 to 94.5 C
   script too_hot.lua: failed

The first line is from ``native_sim``. Log messages do not go to the terminal
with ``--script``, also errors, warnings and the details of a crash. The shell
shows them on its pseudoterminal.

In a CI job
***********

The exit code fails the job. For example, to run all scripts of a folder:

.. code-block:: sh

   set -e
   west build -p -b native_sim bridle-assay/app
   for script in my-scripts/*.lua; do
           build/zephyr/zephyr.exe "--script=$script" --script-timeout=30
   done

Time
****

The simulated time runs as fast as your PC can. A script that waits 60 s ends
after a fraction of a second. For real time, for example to type shell commands
while the script runs, add ``--rt`` after ``--script``.

A script has 60 s of PC time. Then the process ends, also if the script is in a
loop that never sleeps. Such a loop takes no simulated time. Set another limit
with ``--script-timeout=<seconds>``, or ``0`` for no limit.
