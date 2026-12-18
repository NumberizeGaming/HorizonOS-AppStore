# Makes src/hundred/disc.h for Hundred Horizons from openHorizon.iso (MIT licence,
# github.com/NumberizeGaming/openHorizon). Only the sectors that hold data are kept:
# the rest of the 1 MB disc is zeros.
#   ./tools/disc.ps1 -Iso C:\path\to\openHorizon.iso
param([Parameter(Mandatory)][string]$Iso)
$ErrorActionPreference = "Stop"
$d = [IO.File]::ReadAllBytes((Resolve-Path $Iso))
$first = -1; $last = -1
for ($s = 0; $s -lt $d.Length / 2048; $s++) {
    for ($i = $s * 2048; $i -lt ($s + 1) * 2048; $i++) { if ($d[$i]) { if ($first -lt 0) { $first = $s }; $last = $s; break } }
}
$n = ($last - $first + 1) * 2048
$sb = [Text.StringBuilder]::new()
[void]$sb.Append("/* disc.h - openHorizon 1.0 (MIT licence), sectors $first to $last of openHorizon.iso.`n")
[void]$sb.Append("   Made by tools/disc.ps1. The rest of the $([int]($d.Length / 2048))-sector disc is zeros. */`n")
[void]$sb.Append("#define OH_DISC_FIRST $first`n#define OH_DISC_SECTORS $([int]($d.Length / 2048))`n")
[void]$sb.Append("static const unsigned char oh_disc[$n] = {`n")
for ($i = 0; $i -lt $n; $i += 32) {
    $row = for ($k = $i; $k -lt [Math]::Min($i + 32, $n); $k++) { $d[$first * 2048 + $k] }
    [void]$sb.Append(($row -join ",") + ",`n")
}
[void]$sb.Append("};`n")
$out = Join-Path (Split-Path $PSScriptRoot -Parent) "src/hundred/disc.h"
[IO.File]::WriteAllText($out, $sb.ToString())
"disc.h: sectors $first-$last, $n bytes"
