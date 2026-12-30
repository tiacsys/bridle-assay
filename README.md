# Bridle Assay

> [!CAUTION]
> **This is a demonstration, not a medical device and not an in vitro diagnostic (IVD) product.**
> It has no intended medical purpose, went through no conformity assessment, and makes no claim
> to meet any regulation or standard. Do not use it, or values that it shows, for diagnosis,
> treatment, or any decision about the health of people or animals. Do not use it to control
> real heaters, pumps or other equipment: it has no proven protection against faults.

Bridle Assay is a small, emulated laboratory device. It shows how a functional architecture
becomes software with [Zephyr](https://zephyrproject.org/) and
[Bridle](https://github.com/tiacsys/bridle):

* **System functions** say what the device does: heat, move liquid, measure.
  Each one will be a subsystem in this repository.
* **Modalities** say how functions are used: invoke, compose, observe, configure.
  They are services from Zephyr and Bridle, such as the shell or the script engine.
* **Bindings** connect the two. Each one is a small file that Kconfig can switch on or off.

There is no hardware. The device runs on a PC, and the parts below the driver interface are emulated.

## Status

The first system function is the heater, with shell commands such as `heater set 37`. The
manual shows how to use it: [Heat from the shell](doc/manual/tutorials/heat-from-the-shell.rst).
Scripts in Lua use the heater too. Start with the first assay:
[Warm up and cool down](doc/manual/tutorials/warm-up-and-cool-down.rst).

## First steps

Install the host tools first: obey the
[Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html)
of Zephyr, section "Install dependencies".

1. Make a workspace with its own Python environment:

   ```sh
   python3 -m venv ws-assay/.venv
   . ws-assay/.venv/bin/activate
   pip install west
   west init -m https://github.com/tiacsys/bridle-assay ws-assay
   cd ws-assay
   west update
   ```

2. Install the Python packages and the Zephyr SDK:

   ```sh
   west packages pip --install
   west zephyr-export
   west sdk install -t arm-zephyr-eabi
   ```

3. Run the application on your PC (`native_sim`). To stop it, press `Ctrl-C`:

   ```sh
   west build -b native_sim bridle-assay/app
   west build -t run
   ```

   The output contains this line:

   ```text
   <inf> bridle_assay: Bridle Assay started
   ```

4. Run it on an emulated Cortex-M3 board (QEMU). To stop it, press `Ctrl-A`, then `x`:

   ```sh
   west build -p -b mps2/an385 bridle-assay/app
   west build -t run
   ```

   The output contains this line:

   ```text
   <inf> bridle_assay: Bridle Assay started
   ```

5. Run the tests on the two targets:

   ```sh
   west twister -T bridle-assay/app -T bridle-assay/tests -p native_sim -p mps2/an385 --inline-logs
   ```

## Operate the device from a program

On `native_sim`, a program on the PC can heat, pump, measure and send scripts over TCP at
the port 8081, only on the same PC. There is no login.

```sh
pip install -r bridle-assay/app/client/requirements.txt
west build -p -b native_sim/native/64 bridle-assay/app -- \
      -DEXTRA_CONF_FILE=rpc.conf -DEXTRA_DTC_OVERLAY_FILE=rpc.overlay
build/zephyr/zephyr.exe --rt
```

In a second window, run `python bridle-assay/app/client/operate.py`. The manual explains it:
[Operate the device from a program](doc/manual/tutorials/operate-from-a-program.rst).

## Documentation

The documentation is a manual and a C API reference. It links to the documentation of Bridle
and Zephyr. To build it, you need Doxygen and a network connection. In the workspace folder, run:

```sh
pip install -r bridle-assay/doc/requirements.txt
cmake -S bridle-assay/doc -B build/doc
cmake --build build/doc
```

Then open `build/doc/deploy/html/manual/index.html`. The sources are in [`doc/`](doc/manual/index.rst).

## License

[Apache-2.0](LICENSE)
