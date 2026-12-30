.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Warm up and cool down
#####################

In this tutorial, you run your first assay: an emulated heater warms to 37 °C,
an emulated syringe pump adds 5 ml of liquid, and the heater cools down again
after an incubation of 10 s. It runs on your PC, without hardware, and takes about 15 minutes.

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
      [assay] filled: 5.0 ml
      [assay] warm: 36.712 C
      [assay] added: 5 ml
      [assay] cold: 29.989 C
      script assay: done after 30520 ms, highest memory use 24712 bytes

#. Ask the emulated syringe what it holds:

   .. code-block:: console

      uart:~$ syringe status
      volume: 0 ul, overrun: no

   The 5 ml left the syringe.

Read the script
***************

The script is ``bridle-assay/app/scripts/assay.lua``. The engine calls
``setup()``, then ``main()``, then ``teardown()``:

.. literalinclude:: ../../../app/scripts/assay.lua
   :language: lua
   :start-at: -- Other values:

The table ``params`` declares the parameters of the script. The first value of each one is
the default. A start can give other values, within the limits:

.. code-block:: console

   uart:~$ script start assay volume=2 incubate=30

See :ref:`assay-parameters`.

Each step is a function, and ``main()`` calls them in order. ``heat()`` does not
wait, so the syringe fills while the heater warms up.

The sample reacts as soon as the first liquid arrives. Thus ``add_liquid()``
starts a timer with ``timer.start()`` before the pump moves. ``incubate()`` waits
with ``join()`` only for the rest of the time, by default 10 s. The pump needs 2.5 s of them.

``wait_until`` waits for a condition. Give each wait a time limit: it ends the
script with an error if the condition does not come.

``expect_volume()`` ends the script with an error if the syringe does not hold
the right volume, for example after a ``pump move`` of yours. The pump has no
sensor for the liquid: it does not see a blocked motor.

Stop it
*******

#. Start the script again, and end it while the syringe fills:

   .. code-block:: console

      uart:~$ script start assay
      uart:~$ script abort
      <wrn> bridle_assay: heater switched off after the script of assay (aborted)
      script assay: aborted after 2000 ms, highest memory use 24584 bytes
      uart:~$ heater_plant status
      element: off, temperature: 35023 millicelsius
      uart:~$ syringe status
      volume: 3798 ul, overrun: no

   The emulated hardware shows: the heating element has no power, and the pump
   stopped before the syringe was full.

``script stop`` runs ``teardown()``, ``script abort`` does not. The application
switches the heater off and stops the pump after both, and after an error. See
:ref:`outputs-off`.

Try the functions one at a time
*******************************

``script repl assay`` opens a prompt with the functions of the script. It does
not run them:

.. code-block:: console

   uart:~$ script repl assay
   lua> setup()
   start at 29.534 C
   lua> heat()
   lua> fill()
   filled: 5.0 ml
   lua> warm_up()
   warm: 36.724 C
   lua> add_liquid()
   added: 5 ml
   lua> pump.volume()
   0.0

``incubate()`` now waits for the rest of the time of the timer. If the time is
already over, the script prints a warning and continues:

.. code-block:: console

   lua> incubate()
   assay:60: warning: timer of 10 s expired 3.41 s before join()

Without ``add_liquid()`` before it, ``incubate()`` waits the full 10 s.

Leave the prompt with :kbd:`Ctrl+D`. Bridle keeps outputs on after
:kbd:`Ctrl+D`, but this application switches the heater off and stops the pump,
also if a command started them before the prompt.

To stop the application, press :kbd:`Ctrl+C` in the first terminal.

What next
*********

* :doc:`Heat with a script <heat-with-a-script>`
* :doc:`Pump with a script <pump-with-a-script>`
* :doc:`Run the complete assay <full-assay>`
* :doc:`Test your own script on the PC <../howto/test-a-script-on-the-pc>`
* :doc:`The reference of the heater <../reference/heater>`
