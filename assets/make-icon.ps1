# Rebuilds hunter.ico from the two SVGs. Needs Edge or Chrome; run it only after changing the artwork.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$browser = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Google\Chrome\Application\chrome.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $browser) { throw 'Edge or Chrome not found.' }
$work = Join-Path ([IO.Path]::GetTempPath()) ("hunter-icon-" + [guid]::NewGuid())
New-Item -ItemType Directory $work | Out-Null

# A 32-bit icon bitmap: header, bottom-up BGRA rows, then an empty mask because alpha does the masking.
function ConvertTo-IconBitmap([Drawing.Bitmap]$Bmp) {
    $size = $Bmp.Width
    $ms = New-Object IO.MemoryStream
    $w = New-Object IO.BinaryWriter $ms
    $w.Write([uint32]40); $w.Write([int32]$size); $w.Write([int32]($size * 2))
    $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]0); $w.Write([uint32]($size * $size * 4))
    $w.Write((New-Object byte[] 16))
    $area = New-Object Drawing.Rectangle 0, 0, $size, $size
    $data = $Bmp.LockBits($area, [Drawing.Imaging.ImageLockMode]::ReadOnly, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $row = New-Object byte[] ($size * 4)
        for ($y = $size - 1; $y -ge 0; $y--) {
            [Runtime.InteropServices.Marshal]::Copy([IntPtr]($data.Scan0.ToInt64() + $y * $data.Stride), $row, 0, $row.Length)
            $w.Write($row)
        }
    } finally { $Bmp.UnlockBits($data) }
    $w.Write((New-Object byte[] ([Math]::Ceiling($size / 32) * 4 * $size)))
    , $ms.ToArray()
}

function Render([string]$Name) {
    $svg = [IO.File]::ReadAllText((Join-Path $PSScriptRoot "$Name.svg"))
    $page = Join-Path $work "$Name.html"
    $png = Join-Path $work "$Name.png"
    [IO.File]::WriteAllText($page, "<!doctype html><style>body{margin:0}svg{display:block;width:512px;height:512px}</style>$svg")
    $p = Start-Process $browser -PassThru -ArgumentList '--headless=new', '--disable-gpu', '--hide-scrollbars',
        '--default-background-color=00000000', "--user-data-dir=`"$work\profile`"", '--window-size=512,512',
        "--screenshot=`"$png`"", ([uri]$page).AbsoluteUri
    if (-not $p.WaitForExit(20000) -or -not (Test-Path $png)) { throw "Could not render $Name.svg." }
    $png
}

try {
    $large = [Drawing.Image]::FromFile((Render 'hunter'))
    $small = [Drawing.Image]::FromFile((Render 'hunter-small'))
    $sizes = 16, 20, 24, 32, 48, 64, 128, 256
    $frames = foreach ($size in $sizes) {
        $bmp = New-Object Drawing.Bitmap $size, $size
        $g = [Drawing.Graphics]::FromImage($bmp)
        $g.InterpolationMode = 'HighQualityBicubic'
        $g.PixelOffsetMode = 'HighQuality'
        $source = if ($size -le 32) { $small } else { $large }
        $g.DrawImage($source, (New-Object Drawing.Rectangle 0, 0, $size, $size))
        $g.Dispose()
        if ($size -lt 256) {
            $bytes = ConvertTo-IconBitmap $bmp
        } else {
            $ms = New-Object IO.MemoryStream
            $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png)
            $bytes = $ms.ToArray()
        }
        $bmp.Dispose()
        , $bytes
    }
    $large.Dispose(); $small.Dispose()
    $out = New-Object IO.MemoryStream
    $w = New-Object IO.BinaryWriter $out
    $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
    $at = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $edge = [byte]($sizes[$i] % 256)
        $w.Write($edge); $w.Write($edge); $w.Write([byte]0); $w.Write([byte]0)
        $w.Write([uint16]1); $w.Write([uint16]32)
        $w.Write([uint32]$frames[$i].Length); $w.Write([uint32]$at)
        $at += $frames[$i].Length
    }
    foreach ($f in $frames) { $w.Write([byte[]]$f) }
    [IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'hunter.ico'), $out.ToArray())
    "hunter.ico: $($sizes.Count) sizes, $($out.Length) bytes"
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
