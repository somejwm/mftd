# Contributing to MFTD

[Home](README.md) · [Roadmap](docs/project/ROADMAP.md) · [Compatibility notes](https://github.com/somejwm/mftd/issues/new/choose)

Keep the original 2015 code in `legacy/` intact. Changes for Windows 11 belong in `src/`. Use synthetic readings, remove identifying details from examples and avoid publishing raw field logs or operational configuration.

## Build and test

Follow the [MSVC build](README.md#build-from-source) or use an x64 LLVM-MinGW UCRT toolchain with CMake and Ninja on PATH.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=windres
cmake --build build
ctest --test-dir build -V
cpack --config build/CPackConfig.cmake -C Release -B build/package
.\tests\package.ps1 -Directory build/package
```

The package test verifies the SHA-256 digest, extracts the archive, checks configuration discovery and runs its sample. The Windows workflow also tries service registration on an ephemeral runner after a push. No test needs access to field hardware or a live DHCP network.

To omit modules at configure time, use `-DMFTD_DHCP=OFF`, `-DMFTD_FDNS=OFF`, `-DMFTD_MONITOR=OFF`, `-DMFTD_TUNNEL=OFF` or `-DMFTD_HTTP=OFF`. Use a separate build directory and adjust the INI when disabling HTTP or Monitor. Run the full tests with the standard build before submitting a change.

## Review

Describe one observable change and how you verified it. Include the Windows build and compiler version. Link the relevant issue, update the [development log](docs/project/DEVLOG.md) and call out any limits. Keep private network information out of issues and pull requests.
