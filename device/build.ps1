param([switch]$Test, [string]$CompilerDir)
$ErrorActionPreference='Stop'
if(-not $CompilerDir) {
    $roots=@("$env:ProgramFiles\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe",
      "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe")
    $CompilerDir=Get-ChildItem -Path $roots -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty DirectoryName
}
if(-not $CompilerDir) { throw 'MSVC x64 required' }
function Invoke-K98Tool([string]$Name,[string[]]$Parameters) {
    & (Join-Path $CompilerDir "$Name.exe") @Parameters
    if($LASTEXITCODE) { throw "$Name failed ($LASTEXITCODE)" }
}
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Path obj -Force | Out-Null
    $header=Get-Content -LiteralPath 'k98_win.h','audio.c'
    $imports=foreach($module in 'kernel32','user32','hid','cfgmgr32','ole32','bcrypt') {
        $names=foreach($line in $header) {
            if($line -match "^$module .+ __stdcall (\w+)\(") { "    "+$Matches[1] }
        }
        if(-not $names) { throw "No imports found for $module" }
        @("LIBRARY $module.dll",'EXPORTS') + $names | Set-Content -LiteralPath "obj\$module.def" -Encoding ascii
        Invoke-K98Tool lib @('/nologo','/machine:x64',"/def:obj\$module.def","/out:obj\$module.lib") | Out-Host
        "obj\$module.lib"
    }
    $cc=@('/nologo','/c','/std:c17','/W4','/WX','/O2','/Zl','/utf-8')
    Invoke-K98Tool cl ($cc+@('/Foobj\k98_device.obj','k98_device.c'))
    Invoke-K98Tool cl ($cc+@('/Foobj\audio.obj','audio.c'))
    Invoke-K98Tool cl ($cc+@('/Foobj\scene.obj','scene.c'))
    Invoke-K98Tool lib (@('/nologo','/machine:x64','/ignore:4006','/out:obj\k98_device.lib',
        'obj\k98_device.obj','obj\audio.obj','obj\scene.obj')+$imports)
    if($Test) {
        Invoke-K98Tool cl ($cc+@('/Foobj\offline.obj','offline.c'))
        Invoke-K98Tool link @('/nologo','/machine:x64','/nodefaultlib','/entry:test_main','/subsystem:console',
            '/out:obj\offline.exe','obj\offline.obj','obj\kernel32.lib','obj\user32.lib')
        & .\obj\offline.exe
        if($LASTEXITCODE) { throw "Offline test failed at line $LASTEXITCODE" }
        Write-Host "Offline K98 device tests passed"
        Invoke-K98Tool cl ($cc+@('/Foobj\audio_test.obj','audio_test.c'))
        Invoke-K98Tool link @('/nologo','/machine:x64','/nodefaultlib','/entry:test_main','/subsystem:console',
            '/out:obj\audio_test.exe','obj\audio_test.obj','obj\kernel32.lib')
        & .\obj\audio_test.exe
        if($LASTEXITCODE) { throw "Audio test failed at line $LASTEXITCODE" }
        Write-Host "Synthetic K98 audio tests passed"
    }
} finally { Pop-Location }
