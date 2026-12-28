# MFTD

[**Windows 11 preview**](https://github.com/somejwm/mftd/releases/tag/v0.5.0-rc.1) · [Original code](https://github.com/somejwm/mftd/tree/v0.4) · [Field notes](docs/project/DEVLOG.md) · [Releases](https://github.com/somejwm/mftd/releases) · [Feedback](https://github.com/somejwm/mftd/issues/new/choose)

I wrote MFTD in 2014 while working in cable engineering in Indianapolis. Our crews used tablets connected to signal leakage meters. When a meter detected a leak, we wanted the reading to reach the crew while they were still in the field.

MFTD ran on the tablet. It listened on a TCP port and carried the reading to a receiver. I put the adapter **M**onitor, **F**ake DNS, TCP **T**unnel and **D**HCP server in one Windows service. Each part could be switched off. The [v0.4 executable](https://github.com/somejwm/mftd/releases/tag/v0.4) was 935,424 bytes.

This is a piece of my coding history. The Windows 11 edition lets you try the relay today with a made-up reading and no field equipment.

## Try it on Windows 11 x64

Download the [portable ZIP](https://github.com/somejwm/mftd/releases/download/v0.5.0-rc.1/mftd-0.5.0-rc.1-windows-x64.zip) and [SHA-256 checksum](https://github.com/somejwm/mftd/releases/download/v0.5.0-rc.1/mftd-0.5.0-rc.1-windows-x64.zip.sha256). The preview is unsigned. Extract the ZIP and open PowerShell in the folder that contains `bin` and `etc`.

```powershell
.\bin\mftd.exe --check
.\bin\mftd.exe -v
```

Open [local status](http://127.0.0.1:6789/) or [the JSON snapshot](http://127.0.0.1:6789/status.json). Press **Ctrl+C** to stop. The supplied configuration monitors loopback and serves that page locally. It leaves the relay, DNS, DHCP and logging off. No installation or administrator access is needed.

### Follow a sample reading

From the extracted folder, run the [loopback test](https://github.com/somejwm/mftd/blob/master/tests/loopback.ps1) in PowerShell.

```powershell
.\examples\loopback.ps1
```

The script starts its own copy of MFTD with temporary settings. It repeats `sample-001,42.5` over a local TCP connection, checks all 139,264 bytes, then waits for the receiver’s `OK`. It also checks a local DNS answer and the status counters. The test finishes in about seven seconds.

## What changed since 2015?

| Component | Windows 11 preview |
| --- | --- |
| Adapter | Observes an existing IPv4 address and an optional cached neighbor. Windows owns the adapter settings. |
| TCP tunnel | Forwards one client at a time to a fixed destination. Supports replies after the client finishes sending. |
| Fixed DNS | Answers IPv4 address questions on the selected local address. |
| DHCP | Offers a single private pool with persistent leases. Experimental. Only tested with synthetic packets. |
| HTTP | Serves a read-only local status page and JSON counters. |

Start with the new INI. [Configuration, migration and service setup](docs/CONFIGURATION.md) explain which old settings changed. The [2015 source and Makefile](https://github.com/somejwm/mftd/tree/master/legacy) remain available together with the [four original releases](CHANGELOG.md).

## Build from source

Use Visual Studio 2022 or newer with **Desktop development with C++**, the Windows SDK and CMake 3.24 or newer. Run these commands from the repository root.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cpack --config build/CPackConfig.cmake -C Release -B build/package
```

Use `build\Release\mftd.exe -v --config etc\mftd.ini.default` to try the build. The [contributor guide](https://github.com/somejwm/mftd/blob/master/CONTRIBUTING.md) covers LLVM-MinGW, module switches and the package check.

[Roadmap](docs/project/ROADMAP.md) · [Known limits](docs/project/TODO.md) · [Changelog](CHANGELOG.md) · [Windows tests](https://github.com/somejwm/mftd/actions/workflows/windows.yml) · [Original notices](LICENSE) · [Unlicense](UNLICENSE)
