# MFTD field notes

[Home](../../README.md) · [Known limits](TODO.md) · [Roadmap](ROADMAP.md)

## 28 December 2026 · Replaying a reading on Windows 11

**Question.** Can the relay preserve a reading and carry the receiver's reply after the sender has finished?

**Setup.** Windows 11 x64 build 26300, LLVM-MinGW Clang 23.1.8, CMake 4.5.2 and Ninja 1.13.2. The test uses loopback, an ephemeral receiver and a temporary INI whose name includes a space and a Unicode character.

**Method.** Repeat the synthetic line `sample-001,42.5` with a CRLF terminator 8,192 times. Send the bytes through the relay, close the sending half of the connection and compare every byte at the receiver. Return `OK`. Check the local HTTP counters and a DNS query for `a.test`.

**Result.** All 139,264 bytes matched. The two-byte reply arrived. The status snapshot recorded one session, one DNS reply and no relay failures. The timed console stopped cleanly. The configuration and packet suite passed 300 checks including truncated inputs, pool exhaustion, persistence and expiry.

**Limits.** This run used synthetic packets for DHCP. It did not exercise a physical meter, a live DHCP client or a second computer. See [Windows builds](https://github.com/somejwm/mftd/actions/workflows/windows.yml) for the separate MSVC, packaging and service checks.

## 2014–2015 · The original field service

The [first commits](https://github.com/somejwm/mftd/commits/v0.4/) go back to May 2014. The tablet relay was used with signal leakage meters in the Cumulative Leakage Index program. Its job was to move readings. The meter measured the signal.

The original implementation combined Winsock, adapter configuration, a fixed DNS response, an OpenDHCP-derived server and a TCP tunnel. The [last 2015 source revision](https://github.com/somejwm/mftd/tree/d8580597852909072394f74e5e0152b32359d1ee) records the layout before the Windows 11 work.
