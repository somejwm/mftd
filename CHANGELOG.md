# MFTD releases

[Home](README.md) · [Development log](docs/project/DEVLOG.md) · [Release feed](https://github.com/somejwm/mftd/releases.atom)

## 0.5.0-rc.1 · Windows 11 preview

- Build native x64 C++20 with CMake. The ZIP includes a working local configuration, sample test and setup notes.
- Inspect the configuration with `--check`, run in the console or register a manual Windows service.
- Monitor an existing adapter, check counters in a browser and test the TCP relay with a synthetic reading.
- Use explicit settings for fixed DNS and a single DHCP pool. The [migration notes](docs/CONFIGURATION.md) cover the differences from OpenDHCP and the original adapter setup.

## 2014–2015 · Original releases

[0.4](https://github.com/somejwm/mftd/releases/tag/v0.4) · [0.3](https://github.com/somejwm/mftd/releases/tag/v0.3) · [0.2](https://github.com/somejwm/mftd/releases/tag/v0.2) · [0.1](https://github.com/somejwm/mftd/releases/tag/v0.1)

Each historic release retains its original executable. The old default configuration can change adapter settings and start network services. Read the [historic source](https://github.com/somejwm/mftd/tree/master/legacy) before reproducing that environment.
