.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Run the complete assay
######################

In this tutorial, one script warms up, pushes liquid through a tube until the
fluid detector sees it, records for one minute, and cools down. There is no
hardware: the heater, the pump, the tube and the signals are emulated. A run
takes about a minute and a half.

You need a workspace from :doc:`first-steps` and have done
:doc:`warm-up-and-cool-down` and :doc:`measure-with-a-script`.

This is a demonstration, not a medical device. Read the note on the
:doc:`first page <../index>`.

Run it
******

#. Build the application, run it, and open its shell, as in
   :doc:`heat-from-the-shell`:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

#. Start the script:

   .. code-block:: console

      uart:~$ script start full_assay
      uart:~$ [full_assay] detector is dry
      [full_assay] syringe is full
      [full_assay] warm
      [full_assay] fluid detected

#. Now the script records for one minute. Look at the tube in this time:

   .. code-block:: console

      uart:~$ tube status
      holds: 3062 ul, volume up to the detector: 2995 ul

#. Wait for the end of the script:

   .. code-block:: console

      [full_assay] recorded
      [full_assay] syringe is empty
      [full_assay] cold
      script full_assay: done after 87615 ms, highest memory use 25928 bytes

#. Look at the recording. One minute has 6000 samples:

   .. code-block:: console

      uart:~$ measure status
      recording: finished, samples: 6000, missed: 0, lost: 0, fluid: yes, fault: none
      fluid: 2403 mV
      signal-a: 1716 mV
      signal-b: 651 mV
      signal-c: 1284 mV

The detector stops the pump
***************************

The script is ``bridle-assay/app/scripts/full_assay.lua``. This function closes
the loop:

.. literalinclude:: ../../../app/scripts/full_assay.lua
   :language: lua
   :start-at: -- The closed loop
   :end-before: function record

The values in ``params`` are the parameters of the script, for example
``script start full_assay record=120``, see :ref:`assay-parameters`.

``pump.move()`` returns at once. The script waits until the detector sees fluid,
and then stops the pump. The volume of the move is the upper limit: without
fluid, the pump stops after 5 ml.

In the run above, the pump pushed 67 µl more than the volume of the tube. The
detector causes 60 µl of them: it reports fluid only at 1600 mV, when it is 60 %
full. The rest is the time until the pump stops. The detector looks every 10 ms,
and the pump pushes 5 µl in this time. Noise makes a small difference too.

Before anything moves, the script asks ``measure.recording()``. So a recording of somebody
else ends the script at the start, not after the push.

While the script records, it also watches the heater. If the sensor fails or
somebody switches the heater off, the script ends at once with an error.

Insert a new tube
*****************

Use ``tube new`` between two runs.

#. Start the script again without a new tube. The detector still sees fluid, so
   the script stops:

   .. code-block:: console

      uart:~$ script start full_assay
      <wrn> bridle_assay: heater switched off after the script of full_assay (failed)
      full_assay:39: fluid at the detector, insert a new tube
      script full_assay: failed after 98 ms, highest memory use 25512 bytes

#. Insert a new tube. Then the script runs again:

   .. code-block:: console

      uart:~$ tube new
      uart:~$ script start full_assay

#. After the end, look at the tube:

   .. code-block:: console

      uart:~$ tube status
      holds: 5000 ul, volume up to the detector: 3141 ul

   The first tube after a start is always the same: 2995 µl. The volume of each
   other tube is a little different, so the detector sees the fluid a little
   earlier or later. The tube holds all 5 ml, because the script empties the
   syringe at the end.

No fluid
********

Insert a tube that is larger than the 5 ml of the script, and start the script:

.. code-block:: console

   uart:~$ tube new 6000
   uart:~$ script start full_assay
   uart:~$ [full_assay] detector is dry
   [full_assay] syringe is full
   [full_assay] warm
   <wrn> bridle_assay: heater switched off after the script of full_assay (failed)
   full_assay:64: no fluid at the detector, although the syringe is empty
   script full_assay: failed after 12902 ms, highest memory use 25512 bytes

After an early end
******************

If you stop a run early, the syringe can hold a rest. The next run then ends at
once:

.. code-block:: console

   full_assay:34: the syringe is not empty: pump home, wait for 'idle, homed: yes', then tube new, or the result is wrong

#. Use ``pump home``. The command returns at once.
#. Wait until ``pump status`` shows ``activity: idle, homed: yes``.
#. Use ``tube new``.

After a fault of the pump or a stopped homing, the script cannot know the volume,
and this message does not come. Do the same steps then. See :doc:`../reference/tube`.

To stop the application, press ``Ctrl-C`` in the first window.

Next, :doc:`compare two runs <compare-two-runs>` in a browser.
