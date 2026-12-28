.. SPDX-FileCopyrightText: 2026 TiaC Systems
.. SPDX-License-Identifier: Apache-2.0

Build the documentation
#######################

The build makes this manual and the C API reference. It links to the
documentation of Bridle and Zephyr, thus it needs a network connection.

You need a workspace from :doc:`../tutorials/first-steps` and Doxygen. Run the
commands in the workspace folder.

#. Install the Python packages:

   .. code-block:: console

      $ pip install -r bridle-assay/doc/requirements.txt

#. Build both documents:

   .. code-block:: console

      $ cmake -S bridle-assay/doc -B build/doc
      $ cmake --build build/doc

#. Open ``build/doc/deploy/html/manual/index.html``.

A wrong link stops the build
****************************

Each warning stops the build. A link to Bridle or Zephyr with a wrong name gives
a warning. Thus, use these roles for such a link, not a plain URL:

.. code-block:: rst

   :external+zephyr:ref:`getting_started`
   :external+bridle:doc:`Getting started <getting_started>`
