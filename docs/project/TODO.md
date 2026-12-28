# Known limits

[Home](../../README.md) · [Configuration](../CONFIGURATION.md) · [Roadmap](ROADMAP.md)

- The preview is unsigned and targets Windows 11 x64. ARM64, 32-bit Windows and old Windows releases are untested.
- Startup requires the configured listener address to be available. Restart after a network change or a destination DNS change. Hot-plug recovery needs a bench test.
- The relay handles one connection at a time and uses plain TCP. It does not inspect readings, authenticate clients or encrypt traffic.
- The monitor reads the Windows neighbor cache. It performs no active device probe and sends no telemetry.
- Fixed DNS only answers IPv4 A questions over UDP. DHCP supports one range and direct Ethernet clients. Advanced OpenDHCP settings, legacy lease files and relays are outside this preview.
- DHCP packet decisions have automated coverage. A full address exchange over an isolated physical interface remains unverified.
- Optional file logging has no rotation. Leave it off unless needed.
