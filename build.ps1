param(
    [string]$ToolchainRoot = 'C:\32X_Toolchain'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$savedPath = $env:PATH
Push-Location $PSScriptRoot
try {
    $sh = Join-Path $ToolchainRoot 'sh2\bin'
    $env:PATH = "$sh;$(Join-Path $ToolchainRoot 'msys64\mingw64\bin');$(Join-Path $ToolchainRoot 'msys64\usr\bin');$savedPath"
    function Run([string]$Exe, [string[]]$Arguments) {
        & $Exe @Arguments
        if ($LASTEXITCODE -ne 0) { throw "$Exe failed (exit $LASTEXITCODE)" }
    }
    New-Item -ItemType Directory -Force build | Out-Null
    $flags = @('-m2', '-mb', '-O2', '-ffreestanding', '-fno-builtin', '-fno-common',
        '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-std=c++20', '-fno-exceptions',
        '-fno-rtti', '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-Wall', '-Wextra', '-Werror')
    Run "$sh\sh-elf-gcc.exe" @('-m2', '-mb', '-c', 'src/startup.S', '-o', 'build/startup.o')
    $objects = @('build/startup.o')
    foreach ($name in @('main', 'physics', 'scenes', 'renderer', 'hud', 'fixed', 'runtime')) {
        Run "$sh\sh-elf-g++.exe" ($flags + @('-c', "src/$name.cpp", '-o', "build/$name.o"))
        $objects += "build/$name.o"
    }
    Run "$sh\sh-elf-g++.exe" (@('-m2', '-mb', '-nostdlib', '-Wl,-T,linker.ld',
        '-Wl,-Map,build/collisioncube.map', '-o', 'build/collisioncube.elf') + $objects + @('-lgcc'))
    Run "$sh\sh-elf-objcopy.exe" @('-O', 'binary', 'build/collisioncube.elf', 'build/sh2.bin')
    Run "$sh\sh-elf-gcc.exe" @('-m2', '-mb', '-c', 'src/rom.S', '-o', 'build/rom.o')
    Run "$sh\sh-elf-objcopy.exe" @('-O', 'binary', '-j', '.text', 'build/rom.o', 'build/collisioncube.32x')

    $romPath = Join-Path $PWD 'build/collisioncube.32x'
    [byte[]]$rom = [IO.File]::ReadAllBytes($romPath)
    if ($rom.Length -ne 0x40000) { throw 'ROM must be 256 KiB' }
    # Reject the SEGA security block by machine-code signature and text.
    $hex = [BitConverter]::ToString($rom)
    $text = [Text.Encoding]::ASCII.GetString($rom)
    if ($hex.Contains('28-7C-FF-FF-FF-C0-23-FC-00-00-00-00-00-A1-51-28') -or
        $text.Contains('MARS Initial') -or $text.Contains('Copyright SEGA')) {
        throw 'SEGA security block found in ROM'
    }
    [uint32]$sum = 0
    for ($i = 0x200; $i -lt $rom.Length; $i += 2) {
        $sum = ($sum + [uint32]$rom[$i] * 256 + $rom[$i + 1]) -band 65535
    }
    $rom[0x18e] = [byte]($sum -shr 8)
    $rom[0x18f] = [byte]($sum -band 255)
    [IO.File]::WriteAllBytes($romPath, $rom)
    Run "$sh\sh-elf-size.exe" @('build/collisioncube.elf')
    Write-Host ('Built build/collisioncube.32x (256 KiB, checksum {0:X4})' -f $sum)
} finally {
    $env:PATH = $savedPath
    Pop-Location
}
