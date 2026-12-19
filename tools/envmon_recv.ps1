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
        $reader = [System.IO.StreamReader]::new($client.GetStream(), [System.Text.Encoding]::UTF8)
        try {
            while ($null -ne ($line = $reader.ReadLine())) {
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