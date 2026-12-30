.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Measure from the shell
######################

In this tutorial, you record analog signals and use the fluid detector on your
PC. There is no hardware: the signals are emulated.

You need a workspace from :doc:`first-steps`.

#. Build the application, run it, and open its shell, as in
   :doc:`heat-from-the-shell`:

   .. code-block:: console

      $ west build -p -b native_sim bridle-assay/app
      $ west build -t run

#. Read the state. The service always samples, also without a recording:

   .. code-block:: console

      uart:~$ measure status
      recording: none, samples: 0, missed: 0, lost: 0, fluid: no, fault: none
      fluid: 370 mV
      signal-a: 1652 mV
      signal-b: 2284 mV
      signal-c: 1272 mV

   The channel ``fluid`` belongs to the fluid detector. The other three are slow
   waves. All have noise, so your values are different.

#. Put fluid in front of the detector:

   .. code-block:: console

      uart:~$ signals fluid 100
      uart:~$ measure status
      recording: none, samples: 0, missed: 0, lost: 0, fluid: yes, fault: none
      fluid: 2353 mV
      signal-a: 1951 mV
      signal-b: 2076 mV
      signal-c: 1057 mV

   The command ``signals`` belongs to the emulation. It takes the fluid in percent.

#. Take the fluid away, and record for three seconds:

   .. code-block:: console

      uart:~$ signals fluid 0
      uart:~$ measure start 3

#. After three seconds, read the state again. The recording has 100 samples of
   each second, and none is missing:

   .. code-block:: console

      uart:~$ measure status
      recording: finished, samples: 300, missed: 0, lost: 0, fluid: no, fault: none
      fluid: 400 mV
      signal-a: 2100 mV
      signal-b: 1105 mV
      signal-c: 871 mV

#. Start a long recording, and make the ADC fail. Single errors are missing
   samples. After 100 ms, the recording fails:

   .. code-block:: console

      uart:~$ measure start 60
      uart:~$ signals adc fail
      [00:00:03.020,000] <err> adc_emul: failed to read channel 0 (err -5)
      ...
      [00:00:03.120,000] <err> measure: the ADC gives no samples
      uart:~$ measure status
      recording: failed, samples: 201, missed: 11, lost: 0, fluid: no, fault: the ADC gives no samples

#. Repair the ADC. The fault ends after at most one second:

   .. code-block:: console

      uart:~$ signals adc ok
      [00:00:04.120,000] <inf> measure: the ADC gives samples again

To stop the application, press ``Ctrl-C`` in the first window.
