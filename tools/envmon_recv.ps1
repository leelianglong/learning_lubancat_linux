param(
    [int]$Port = 8080,
    [string]$LogFile = (Join-Path $env:USERPROFILE 'envmon-rx.log')
)

$listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Any, $Port)
$listener.Start()
Write-Host "listening on 0.0.0.0:$Port"
Write-Host "log file: $LogFile"

try {
    while ($true) {
        $client = $listener.AcceptTcpClient()
        Write-Host "[$(Get-Date -Format 'HH:mm:ss')] connected: $($client.Client.RemoteEndPoint)"
        # envmon 每个 TCP 连接只发一行 JSON，然后自己 CIPCLOSE。
        # 所以只读一行就关掉、马上回去 Accept。
        # 千万不要 while(ReadLine()) 等 EOF：一旦对端 FIN 没到（半开），
        # PowerShell 会永远卡在 ReadLine()，后面的连接全堆在内核 backlog 里。
        $client.ReceiveTimeout = 10000
        $reader = [System.IO.StreamReader]::new($client.GetStream(), [System.Text.Encoding]::UTF8)
        try {
            $line = $reader.ReadLine()
            if ($null -ne $line) {
                $entry = "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') $line"
                Write-Host $entry
                Add-Content -Path $LogFile -Value $entry -Encoding UTF8
            }
        }
        catch {
            Write-Host "connection error: $($_.Exception.Message)"
        }
        finally {
            $reader.Dispose()
            $client.Close()
            Write-Host "[$(Get-Date -Format 'HH:mm:ss')] disconnected"
        }
    }
}
finally {
    $listener.Stop()
}