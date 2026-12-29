.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Warm up and cool down
#####################

In this tutorial, you run your first assay: an emulated heater warms to 37 °C,
stays there for 10 s, and cools down again. It runs on your PC, without
hardware, and takes about 15 minutes.

You know Zephyr, and its host tools are installed, as the
:external+zephyr:ref:`Getting Started Guide <getting_started>` says.

Get the project
***************

.. code-block:: console

   $ python3 -m venv ws-assay/.venv
   $ . ws-assay/.venv/bin/activate
   $ pip install west
   $ west init -m https://github.com/tiacsys/bridle-assay ws-assay
   $ cd ws-assay
   $ west update
   $ west packages pip --install
   $ west zephyr-export
   $ west sdk install -t arm-zephyr-eabi

``native_sim`` builds with the compiler of your PC, but Bridle still needs the
Zephyr SDK.

Run the assay
*************

#. Build the application for ``native_sim`` and run it:

   .. code-block:: console

      $ west build -b native_sim bridle-assay/app
      $ west build -t run
      uart connected to pseudotty: /dev/pts/2

#. Open the shell in a second terminal, with the name that the first one shows:

   .. code-block:: console

      $ screen /dev/pts/2

   To leave ``screen`` later, press :kbd:`Ctrl+A`, then :kbd:`K`, then :kbd:`Y`.

#. Start the script and wait about half a minute:

   .. code-block:: console

      uart:~$ script start assay
      uart:~$ [assay] start at 20.0 C
      [assay] warm: 36.712 C
      [assay] cold: 29.974 C
      script assay: done after 30140 ms, highest memory use 16656 bytes

Read the script
***************

The script is ``bridle-assay/app/scripts/assay.lua``. The engine calls
``setup()``, then ``main()``, then ``teardown()``:

.. literalinclude:: ../../../app/scripts/assay.lua
   :language: lua
   :start-at: local WARM

``wait_until`` waits for a condition. Give each wait a time limit: it ends the
script with an error if the condition does not come.

Stop it
*******

#. Start the script again, and end it while it heats:

   .. code-block:: console

      uart:~$ script start assay
      uart:~$ script abort
      <wrn> bridle_assay: heater switched off after the script of assay (aborted)
      script assay: aborted after 2000 ms, highest memory use 16416 bytes
      uart:~$ heater_plant status
      element: off, temperature: 32800 millicelsius

   ``heater_plant status`` shows what the emulated hardware does: the heating
   element has no power.

``script stop`` runs ``teardown()``, ``script abort`` does not. The application
switches the heater off after both, and after an error. See
:ref:`outputs-off`.

Try the functions one at a time
*******************************

``script repl assay`` opens a prompt with the functions of the script. It does
not run them:

.. code-block:: console

   uart:~$ script repl assay
   lua> setup()
   start at 31.99 C
   lua> heater.set(37)
   lua> heater.reached()
   true
   lua> heater.temperature()
   37.005

Leave the prompt with :kbd:`Ctrl+D`. Bridle keeps outputs on after
:kbd:`Ctrl+D`, but this application switches the heater off, also if it was on
before the prompt.

To stop the application, press :kbd:`Ctrl+C` in the first terminal.

What next
*********

* :doc:`Heat with a script <heat-with-a-script>`
* :doc:`Test your own script on the PC <../howto/test-a-script-on-the-pc>`
* :doc:`The reference of the heater <../reference/heater>`
