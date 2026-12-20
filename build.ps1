param([switch]$Test)
$ErrorActionPreference='Stop'
$roots=@("$env:ProgramFiles\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe",
    "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe")
$vc=Get-ChildItem -Path $roots -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty DirectoryName
if(!$vc){throw 'Visual Studio MSVC x64 is required'}
function Invoke-NativeBuild([string]$Name,[string[]]$Parameters){
    & (Join-Path $vc "$Name.exe") @Parameters
    if($LASTEXITCODE){throw "$Name failed ($LASTEXITCODE)"}
}
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force -Path obj,dist | Out-Null
    & .\device\build.ps1 -CompilerDir $vc -Test:$Test
    $cc=@('/nologo','/c','/std:c17','/W4','/WX','/O2','/Zl','/utf-8')
    $ld=@('/nologo','/machine:x64','/nodefaultlib','/dynamicbase','/nxcompat','/highentropyva','/cetcompat','/Brepro')
    if($Test){
        Invoke-NativeBuild cl ($cc+@('/Foobj\test.obj','test.c'))
        Invoke-NativeBuild link ($ld+@('/entry:test_main','/subsystem:console','/out:obj\test.exe','obj\test.obj','device\obj\kernel32.lib','device\obj\user32.lib'))
        & .\obj\test.exe
        if($LASTEXITCODE){throw "Mock host test failed at line $LASTEXITCODE"}
        Write-Host 'Mock host tests passed'
    }
    Invoke-NativeBuild cl ($cc+@('/Foobj\plugin.obj','plugin.c'))
    Invoke-NativeBuild link ($ld+@('/dll','/noentry','/version:3.1','/out:dist\K98Native64.dll','/implib:obj\plugin.lib','obj\plugin.obj','device\obj\k98_device.lib'))
    Get-FileHash -LiteralPath 'dist\K98Native64.dll'
} finally { Pop-Location }
