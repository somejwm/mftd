# Configuration and migration

[Home](../README.md) · [Known limits](project/TODO.md)

## First run

Keep the ZIP layout intact. MFTD looks beside the executable for `mftd.ini`, then in `..\etc\mftd.ini`. An explicit `--config PATH` takes precedence. A malformed file stops startup. Use UTF-8, one key per line and `;` for comments. Keys ignore case. Restart MFTD to apply edits.

```powershell
.\bin\mftd.exe --check --config .\etc\mftd.ini
.\bin\mftd.exe -v --run-for 30
```

The check reads the INI without opening listeners. Port availability, host resolution and the selected DHCP adapter are checked when the relevant service starts. A bind error fails startup. If port 6789 is occupied, edit the HTTP port and open the matching URL.

## Settings

| Section | Key | Meaning |
| --- | --- | --- |
| Services | Monitor, HTTP, Tunnel, FDNS, DHCP | Set each to 1 or 0. Omitted switches are off. Enable at least one. |
| Adapter | ip | One IPv4 address already assigned by Windows. Use 127.0.0.1 or a private address. |
| Adapter | mode, bindonly | Only `observe` and `1` are accepted. The program never runs netsh or changes an IP. |
| Monitor | ip | Optional peer. The monitor checks the selected interface and Windows neighbor cache every two seconds. A cache entry alone cannot confirm reachability. |
| HTTP | Server | `127.0.0.1:6789` by default. `localhost` maps to IPv4 loopback. GET / and GET /status.json return local snapshots. |
| Tunnel | host, lport, rport | One DNS name or IPv4 destination, local listening port and remote port. Resolves at startup. Connect timeout is 10 seconds. Idle timeout is five minutes. |
| FDNS | ip, port | Fixed IPv4 answer and UDP port. The sample uses 1053. Omit the port for 53. Only single IN questions are supported. Other record types receive an empty answer. |
| Logging | LogLevel | None or 0 disables file logs. 1 records lifecycle events, 2 adds adapter and relay summaries, 3 adds DNS and lease counts. |
| RANGE_SET | DHCPRange, SubNetMask, AddressTime | Inclusive first-last, contiguous /16 to /30 mask and lease seconds from 60 to 86400. Limit of 1024 addresses. |
| RANGE_SET | DomainServer, Router | Optional DNS and gateway addresses outside the pool. Router must be on the selected subnet. |

### Local relay

To use your own local test receiver on TCP 18081, leave the sample adapter alone, set `Tunnel=1` in Services and start the receiver before sending data to TCP 18080. The relay forwards bytes unchanged. It provides no encryption or authentication. Keep it on a trusted, isolated link and use application-level protection if needed. The status page reports counts without exposing payloads or peer identifiers.

### DHCP lab boundary

DHCP stays off in the ZIP. Only try it on a physically isolated test link with no other DHCP server. Set the adapter's private IPv4 address and prefix in Windows first. The configured IP must be on the pool subnet and outside the pool. Windows must report the same prefix. MFTD receives UDP 67 broadcasts with a [Winsock interface allowlist](https://learn.microsoft.com/en-us/windows/win32/winsock/ipproto-ip-socket-options) and selects the outgoing interface for replies. Do not enable it on a shared LAN. Real client discovery, renewal and adapter removal still need a physical lab test.

## Optional Windows service

Use a protected installation folder. From an elevated PowerShell window in the **extracted** directory, copy a fresh package, check it and register it. If a service named `mftd` or the destination directory exists, review that installation before proceeding.

```powershell
$target = Join-Path $env:ProgramFiles 'MFTD'
if (Test-Path -LiteralPath $target) { throw 'Review the existing installation first' }
New-Item -ItemType Directory -Path $target | Out-Null
Copy-Item -LiteralPath .\bin, .\etc -Destination $target -Recurse
Set-Location -LiteralPath $target
.\bin\mftd.exe --check
.\bin\mftd.exe -i
Start-Service mftd
Get-Service mftd
```

Registration uses the Windows [LocalService account](https://learn.microsoft.com/en-us/windows/win32/services/localservice-account) with manual startup. It records absolute executable and configuration paths. Keep both files readable by that account and writable only by administrators. Stop the console instance before starting the service. For a startup error, check the Application event log or run the same configuration with `-v` after stopping the service.

```powershell
Stop-Service mftd
.\bin\mftd.exe -u
```

Removal retains files. File logs and lease state live in the running account’s local application data folder under `MFTD`. Console and service accounts have separate state. Keep one account per DHCP pool and retain its lease file across restarts.

## Coming from v0.4

Keep the original folder and lease state separate. Start from the new sample and copy over only supported settings. Select the existing address by IP instead of adapter descriptions or list files. Manage static and DHCP adapter modes in Windows. The preview rejects automatic adapter changes, multiple ranges, reservations, replication, advanced OpenDHCP options, remote HTTP status and old monitoring URLs. The original binary state format is incompatible. Let old leases expire before switching servers.

For comparison, see the [original defaults](https://github.com/somejwm/mftd/blob/v0.4/etc/mftd.ini.default) and the [complete 2015 tree](https://github.com/somejwm/mftd/tree/d8580597852909072394f74e5e0152b32359d1ee).
