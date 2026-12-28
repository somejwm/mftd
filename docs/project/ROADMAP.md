# Maintenance roadmap

[Home](../../README.md) · [Field notes](DEVLOG.md) · [Known limits](TODO.md)

MFTD is a personal field engineering project. Keep the 2014–2015 history readable and the Windows 11 build small enough to try on one machine.

| Question | Evidence needed |
| --- | --- |
| Can the relay still carry a complete reading? | [Repeat the loopback example](../../README.md#follow-a-sample-reading) on each release. |
| Can the service survive a device reconnect? | Remove and reconnect an isolated USB adapter. Record address detection and listener recovery. |
| Is the DHCP subset ready for a physical bench? | Verify discovery, address assignment, renewal, expiry and interface isolation with a separate test client. |
| Which historic options still matter? | Collect a reproducible compatibility report before adding another option. |
