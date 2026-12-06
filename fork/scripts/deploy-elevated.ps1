param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Target
)

$ErrorActionPreference = "Stop"

$src = (Resolve-Path -LiteralPath $Source).Path
$srcExe = Join-Path $src "bin\xournalpp.exe"
if (!(Test-Path -LiteralPath $srcExe)) {
    throw "Source is not an Xournal++ install prefix: $src"
}

$targetExe = Join-Path $Target "bin\xournalpp.exe"
$running = Get-Process -Name xournalpp -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith($Target, [StringComparison]::OrdinalIgnoreCase) }
if ($running) {
    throw "Close Xournal++ Notebook before installing."
}

$robocopy = Join-Path $env:SystemRoot "System32\robocopy.exe"
# /E does not purge the target: Uninstall.exe and user-added files are kept.
$argLine = '"{0}" "{1}" /E /COPY:DAT /DCOPY:DAT /R:2 /W:1 /NFL /NDL /NJH /NJS /NP' -f $src, $Target
Start-Process -FilePath $robocopy -ArgumentList $argLine -Verb RunAs -Wait | Out-Null

if (!(Test-Path -LiteralPath $targetExe)) {
    throw "Install failed: $targetExe is missing"
}
$srcSize = (Get-Item -LiteralPath $srcExe).Length
$dstSize = (Get-Item -LiteralPath $targetExe).Length
if ($srcSize -ne $dstSize) {
    throw "Install failed: xournalpp.exe size $dstSize != $srcSize"
}

$icon = Join-Path $Target "share\xournalpp\ui\iconsNotebook\hicolor\scalable\actions\xopp-nb-add-symbolic.svg"
if (!(Test-Path -LiteralPath $icon)) {
    throw "Install failed: notebook dock icon missing under $Target"
}

Write-Output "installed $targetExe ($dstSize bytes)"
