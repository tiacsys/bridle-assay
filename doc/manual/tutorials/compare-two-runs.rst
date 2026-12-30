.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Compare two runs of the assay
#############################

In this tutorial, you run the complete assay two times and watch it in a browser.
Then you compare the two runs. You find out why the detector sees the fluid
earlier in the second run. It takes about five minutes.

You need a browser on the same PC, and have done :doc:`full-assay`. Your times and
volumes are a little different from those on this page.

Run the assay two times
***********************

#. Build the application with the live view, and run it:

   .. code-block:: console

      $ west build -p -b native_sim/native/64 bridle-assay/app -- \
            -DEXTRA_CONF_FILE=live-view.conf
      $ build/zephyr/zephyr.exe --rt
      uart connected to pseudotty: /dev/pts/2

#. Open http://localhost:8080 in a browser. Wait until the page shows
   ``Connected``. The page records from this moment. If you close or reload it, the
   recording is lost. If it connects after the start of a script, the times of this
   run are not certain, and the table shows ``?``.

#. In a second window, open the shell with the name that you see. Start the
   script, and wait for its end:

   .. code-block:: console

      $ screen /dev/pts/2
      uart:~$ script start full_assay
      uart:~$ [full_assay] detector is dry
      ...
      uart:~$ [full_assay] cold
      uart:~$ script full_assay: done after 87608 ms, highest memory use 33240 bytes

#. Look at the tube:

   .. code-block:: console

      uart:~$ tube status
      holds: 5000 ul, volume up to the detector: 2995 ul

#. Insert a new tube, and run the script again. Wait for its end:

   .. code-block:: console

      uart:~$ tube new
      uart:~$ script start full_assay
      ...
      uart:~$ script full_assay: done after 85271 ms, highest memory use 33128 bytes
      uart:~$ tube status
      holds: 5000 ul, volume up to the detector: 2906 ul

#. Click :guilabel:`Save recording`. The file contains both runs. You can open it
   later with :guilabel:`Open recording`, also without the application.

Compare the runs
****************

#. Under :guilabel:`Run`, choose the first run of ``full_assay``. Under
   :guilabel:`Compare with`, choose the second one. The first run is A, the second
   one is B. The curves of B are dashed.

#. Look at the table on the right. Both runs start at 0. Find these lines:

   .. list-table::
      :header-rows: 1

      * - Event
        - A
        - B
        - B − A
      * - ``script print: warm``
        - 4.603
        - 2.602
        - -2.001
      * - ``script print: fluid detected``
        - 10.720
        - 8.540
        - -2.180

   In the second run, the detector saw the fluid 2.180 s earlier. Most of this
   time comes from the heater: the block was still at 29 °C from the first run, so
   it was warm earlier. The curve of the temperature shows this too.

#. Remove this part. Under :guilabel:`Align at`, choose ``script print: warm``. Now
   both runs have the time 0 at the moment when the pump starts to push:

   .. list-table::
      :header-rows: 1

      * - Event
        - A
        - B
        - B − A
      * - ``script print: fluid detected``
        - 6.117
        - 5.938
        - -0.179

.. figure:: images/compare-two-runs.png
   :alt: The curves of both runs, and a table with the times of the events

   Both runs, aligned at ``script print: warm``. To see only this part, draw over it
   with the mouse.

These 0.179 s come from the tube. The pump pushes 0.5 ml in a second, so it pushed
approximately 90 µl less. The second tube is 89 µl smaller. The rest is the noise of
the detector.

See the delay of the detector
*****************************

The pump stops only after the fluid is at the detector. Look at this delay:

#. Under :guilabel:`Compare with`, choose ``–``. The page shows only the first run.

#. In the list of events, find ``measure fluid: true``. In the run above, its time is
   16.550. The times are now those of the device.

#. In the plot ``measure``, draw with the mouse over a short time before and after
   this event. Repeat this until the plot shows less than half a second.

The curve ``fluid`` starts to rise at approximately 16.43 s: the fluid arrives. At
16.55 s it is above 1600 mV, and the curve ``volume`` of the pump ends. The delay is
approximately 0.12 s. In this time, the pump pushes 60 µl more.

These 60 µl come from the threshold of the detector: it reports the fluid only at
1600 mV, when it is 60 % full. The script adds nothing that you can see here. The
events ``measure fluid: true`` and ``pump state: idle`` have the same time, because
``native_sim`` does not count the time that a program needs to calculate. On real
hardware, there is a small delay between these two events too.

Click :guilabel:`Follow` to see the complete run again. To stop the application,
press ``Ctrl-C`` in the first window.
