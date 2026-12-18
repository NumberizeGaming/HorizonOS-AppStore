# Builds every app in apps.json into apps/<File>.hzapp, then makes the website from apps.json.
#   ./tools/build.ps1 -Zig C:\path\to\zig.exe            apps and site
#   ./tools/build.ps1 -SiteOnly                          just the site
param([string]$Zig = "zig", [switch]$SiteOnly)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$apps = Get-Content -Raw apps.json | ConvertFrom-Json

function Run($exe, $argv, $what) {
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "failed: $what" }
}
function FileName($a) { ($a.name -replace '[^A-Za-z0-9]', '') + ".hzapp" }

if (-not $SiteOnly) {
    New-Item -ItemType Directory -Force build, apps | Out-Null
    Run $Zig @("cc", "-O2", "-o", "build/mkhzapp.exe", "sdk/mkhzapp.c") "mkhzapp"
    $cf = @("-ffreestanding", "-fno-pic", "-fno-stack-protector", "-O2", "-fno-builtin", "-Wall", "-Werror", "-fno-sanitize=all", "-c")
    $targets = @(@{ t = "x86-freestanding-none"; x = @("-mcpu=i686"); n = "32"; m = "elf_i386" },
                 @{ t = "x86_64-freestanding-none"; x = @("-mcmodel=large", "-mno-red-zone"); n = "64"; m = "elf_x86_64" })
    foreach ($t in $targets) { Run $Zig (@("cc", "-target", $t.t) + $t.x + $cf + @("sdk/hzrt.c", "-o", "build/hzrt$($t.n).o")) "hzrt" }
    foreach ($a in $apps) {
        foreach ($t in $targets) {
            Run $Zig (@("cc", "-target", $t.t) + $t.x + $cf + @("src/$($a.id).c", "-o", "build/$($a.id)$($t.n).o")) "$($a.id) ($($t.n)-bit)"
            Run $Zig @("ld.lld", "-m", $t.m, "--emit-relocs", "-static", "-nostdlib", "-T", "sdk/app.ld",
                       "-o", "build/$($a.id)$($t.n).elf", "build/$($a.id)$($t.n).o", "build/hzrt$($t.n).o") "link $($a.id)"
        }
        Run "build/mkhzapp.exe" @("-o", "apps/$(FileName $a)", "-name", $a.name, "-author", $a.author, "-version", $a.version,
                                  "-desc", $a.short, "-icon", "icons/$($a.id).bmp",
                                  "-i386", "build/$($a.id)32.elf", "-x86_64", "build/$($a.id)64.elf") "pack $($a.id)"
        Write-Host ("{0,-16} {1,7} bytes" -f (FileName $a), (Get-Item "apps/$(FileName $a)").Length)
    }
}

& (Join-Path $PSScriptRoot "site.ps1")
