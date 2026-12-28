# Run a synthetic field reading through a disposable, loopback-only profile.
param([string]$Exe = (Join-Path $PSScriptRoot '..\bin\mftd.exe'))
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path -LiteralPath $Exe).Path
$local = [Net.IPAddress]::Loopback
$receiver = [Net.Sockets.TcpListener]::new($local, 0)
$relay = [Net.Sockets.TcpListener]::new($local, 0)
$web = [Net.Sockets.TcpListener]::new($local, 0)
$udp = [Net.Sockets.UdpClient]::new([Net.IPEndPoint]::new($local, 0))
$ini = Join-Path ([IO.Path]::GetTempPath()) ("MFTD " + [char]0x03A9 + [guid]::NewGuid().ToString('N') + '.ini')
$process = $client = $device = $dns = $null
function Read-BytesExactly($Stream, [int]$Count) {
    $buffer = [byte[]]::new($Count)
    $offset = 0
    while ($offset -lt $Count) {
        $n = $Stream.Read($buffer, $offset, $Count - $offset)
        if (!$n) { throw "Only received $offset of $Count bytes" }
        $offset += $n
    }
    return ,$buffer
}
try {
    $receiver.Start()
    $relay.Start()
    $web.Start()
    $sourcePort = $relay.LocalEndpoint.Port
    $targetPort = $receiver.LocalEndpoint.Port
    $httpPort = $web.LocalEndpoint.Port
    $dnsPort = $udp.Client.LocalEndPoint.Port
    @"
[Services]
HTTP=1
Monitor=1
Tunnel=1
FDNS=1
DHCP=0
[Adapter]
ip=127.0.0.1
[HTTP]
Server=127.0.0.1:$httpPort
[Tunnel]
host=127.0.0.1
lport=$sourcePort
rport=$targetPort
[FDNS]
port=$dnsPort
ip=127.0.0.1
"@ | Set-Content -LiteralPath $ini -Encoding UTF8
    $relay.Stop()
    $web.Stop()
    $udp.Close()
    $info = [Diagnostics.ProcessStartInfo]::new($Exe, ('-v --config "' + $ini + '" --run-for 6'))
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $process = [Diagnostics.Process]::Start($info)
    $url = "http://127.0.0.1:$httpPort/"
    $browser = [Net.WebClient]::new()
    $browser.Proxy = $null
    $page = ''
    for ($try = 0; $try -lt 35 -and !$page; $try++) {
        if ($process.HasExited) { throw 'MFTD exited before the test' }
        try { $page = $browser.DownloadString($url) }
        catch { Start-Sleep -Milliseconds 80 }
    }
    if ($page -notmatch 'Local status') { throw 'Local status page unavailable' }
    $dns = [Net.Sockets.UdpClient]::new([Net.Sockets.AddressFamily]::InterNetwork)
    $dns.Client.ReceiveTimeout = 2000
    $dns.Connect($local, $dnsPort)
    # A query for a.test
    [byte[]]$query = 42,123,1,0,0,1,0,0,0,0,0,0,1,97,4,116,101,115,116,0,0,1,0,1
    [void]$dns.Send($query, $query.Length)
    $source = [Net.IPEndPoint]::new($local, 0)
    $answer = $dns.Receive([ref]$source)
    if ($answer.Length -ne 40 -or $answer[7] -ne 1 -or ($answer[36..39] -join '.') -ne '127.0.0.1') {
        throw 'DNS answer mismatch'
    }
    $client = [Net.Sockets.TcpClient]::new()
    $client.ReceiveTimeout = $client.SendTimeout = 2500
    $client.Connect($local, $sourcePort)
    if (!$receiver.Server.Poll(2500000, [Net.Sockets.SelectMode]::SelectRead)) { throw 'Relay did not connect' }
    $device = $receiver.AcceptTcpClient()
    $device.ReceiveTimeout = $device.SendTimeout = 2500
    $a = $client.GetStream()
    $b = $device.GetStream()
    $reading = 'sample-001,42.5'
    [byte[]]$bytes = [Text.Encoding]::ASCII.GetBytes(($reading + "`r`n") * 8192)
    $a.Write($bytes, 0, $bytes.Length)
    $client.Client.Shutdown([Net.Sockets.SocketShutdown]::Send)
    $received = Read-BytesExactly $b $bytes.Length
    if ([Convert]::ToBase64String($received) -cne [Convert]::ToBase64String($bytes) -or $b.ReadByte() -ne -1) {
        throw 'Reading or end of stream changed'
    }
    [byte[]]$ack = [Text.Encoding]::ASCII.GetBytes('OK')
    $b.Write($ack, 0, $ack.Length)
    $device.Client.Shutdown([Net.Sockets.SocketShutdown]::Send)
    if ([Text.Encoding]::ASCII.GetString((Read-BytesExactly $a 2)) -cne 'OK' -or $a.ReadByte() -ne -1) {
        throw 'Missing receiver acknowledgement'
    }
    $state = $browser.DownloadString($url + 'status.json') | ConvertFrom-Json
    if (!$state.adapter -or $state.dhcp -or $state.answers -ne 1 -or $state.sent -ne $bytes.Length -or
        $state.received -ne 2 -or $state.sessions -ne 1 -or $state.failures) { throw 'Status counters disagree' }
    if (!$process.WaitForExit(8500) -or $process.ExitCode) { throw 'Timed shutdown failed' }
    Write-Output "Synthetic reading $reading, $($bytes.Length) bytes matched, reply OK. Local DNS and HTTP passed."
} finally {
    foreach ($socket in @($device, $client, $dns, $udp, $browser)) { if ($socket) { $socket.Dispose() } }
    foreach ($listener in @($receiver, $relay, $web)) { $listener.Stop() }
    if ($process) {
        if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
        $process.Dispose()
    }
    if (Test-Path -LiteralPath $ini) { Remove-Item -LiteralPath $ini }
}
