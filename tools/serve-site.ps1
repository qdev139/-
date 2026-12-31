<#
.SYNOPSIS
  Opens the Sora website on your own PC (http://localhost:8765) so you can look at it before uploading.
  Stop it with Ctrl+C. Only your own computer can reach it.
#>
param([int]$Port = 8765)

$root = Join-Path (Split-Path $PSScriptRoot -Parent) "site"
$mime = @{
    ".html" = "text/html; charset=utf-8"; ".css" = "text/css; charset=utf-8"; ".js" = "text/javascript; charset=utf-8"
    ".json" = "application/json"; ".png" = "image/png"; ".webp" = "image/webp"; ".jpg" = "image/jpeg"; ".gif" = "image/gif"
    ".svg" = "image/svg+xml"; ".ttf" = "font/ttf"; ".mp4" = "video/mp4"; ".ogg" = "audio/ogg"; ".mp3" = "audio/mpeg"
    ".geode" = "application/octet-stream"; ".zip" = "application/zip"
}

$listener = New-Object System.Net.HttpListener
$listener.Prefixes.Add("http://localhost:$Port/")
$listener.Start()
Write-Host "Synca site: http://localhost:$Port/   (Ctrl+C to stop)" -ForegroundColor Magenta

try {
    while ($listener.IsListening) {
        $ctx = $listener.GetContext()
        $res = $ctx.Response
        try {
            $path = [Uri]::UnescapeDataString($ctx.Request.Url.AbsolutePath)
            if ($path.EndsWith("/")) { $path += "index.html" }
            $file = [System.IO.Path]::GetFullPath((Join-Path $root $path.TrimStart("/")))
            if (-not $file.StartsWith($root) -or -not (Test-Path -LiteralPath $file -PathType Leaf)) {
                $res.StatusCode = 404
                $b = [Text.Encoding]::UTF8.GetBytes("404")
                $res.OutputStream.Write($b, 0, $b.Length)
            } else {
                $ext = [System.IO.Path]::GetExtension($file).ToLower()
                $res.ContentType = $(if ($mime.ContainsKey($ext)) { $mime[$ext] } else { "application/octet-stream" })
                $res.Headers["Accept-Ranges"] = "bytes"
                $res.Headers["Cache-Control"] = "no-cache"
                $fs = [System.IO.File]::Open($file, "Open", "Read", "ReadWrite")
                try {
                    $len = $fs.Length; $start = 0; $end = $len - 1
                    $range = $ctx.Request.Headers["Range"]
                    if ($range -match "bytes=(\d*)-(\d*)") {
                        if ($Matches[1] -ne "") { $start = [long]$Matches[1] }
                        if ($Matches[2] -ne "") { $end = [long]$Matches[2] }
                        if ($Matches[1] -eq "" -and $Matches[2] -ne "") { $start = [math]::Max(0, $len - [long]$Matches[2]); $end = $len - 1 }
                        if ($end -ge $len) { $end = $len - 1 }
                        $res.StatusCode = 206
                        $res.Headers["Content-Range"] = "bytes $start-$end/$len"
                    }
                    $count = $end - $start + 1
                    $res.ContentLength64 = $count
                    [void]$fs.Seek($start, "Begin")
                    $buf = New-Object byte[] 65536
                    while ($count -gt 0) {
                        $n = $fs.Read($buf, 0, [int][math]::Min($buf.Length, $count))
                        if ($n -le 0) { break }
                        $res.OutputStream.Write($buf, 0, $n)
                        $count -= $n
                    }
                } finally { $fs.Dispose() }
            }
        } catch { <# the browser closed the connection (video seeking does this) #> }
        finally { try { $res.OutputStream.Close() } catch {} }
    }
} finally { if ($listener.IsListening) { $listener.Stop() } }
