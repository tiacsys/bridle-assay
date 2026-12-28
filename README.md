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

Just started, nothing works yet. The first function will be the heater.

## Workspace

```sh
west init -m https://github.com/tiacsys/bridle-assay ws-assay
cd ws-assay
west update
```

## License

[Apache-2.0](LICENSE)
