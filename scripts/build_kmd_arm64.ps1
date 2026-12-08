<#
.SYNOPSIS
    Build Adreno732.sys (ARM64 WDDM KMD) for the Xiaomi Pad 7 / SM7675 (uke) target.

.DESCRIPTION
    Compiles the kernel-mode driver with the MSVC ARM64 toolset and the WDK 10.0.26100
    kernel libraries, then optionally test-signs the result.

    The real SMCCC entry point must be assembled with armasm64: the GNU-syntax
    src/smc_arm64.S in the tree is not accepted by armasm64, and a no-op SMC makes every
    ScmCall64() look like a failure, which blocks GPU bring-up. This script emits the
    ARMASM translation and links it in.

.PARAMETER OutDir
    Output directory. Defaults to <repo>/out.

.PARAMETER Sign
    Test-sign Adreno732.sys with the certificate in -CertThumbprint.

.PARAMETER CertThumbprint
    SHA-1 thumbprint of the test certificate in the local certificate store.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out -Sign
#>
param(
    [string]$KitsRoot = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$WdkVersion = '10.0.26100.0',
    [string]$OutDir = (Join-Path (Split-Path -Parent $PSScriptRoot) 'out'),
    [switch]$Sign,
    [string]$CertThumbprint = ''
)
$ErrorActionPreference = 'Stop'

$srcRoot = Split-Path -Parent $PSScriptRoot
$src = Join-Path $srcRoot 'src'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found; install Visual Studio with the ARM64 C++ tools' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath 2>$null | Select-Object -First 1
if (-not $vs) { throw 'No Visual Studio installation with Microsoft.VisualStudio.Component.VC.Tools.ARM64' }
$ver = (Get-Content (Join-Path $vs 'VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt') -TotalCount 1).Trim()
$msvc = Join-Path $vs ('VC\Tools\MSVC\' + $ver)
$cl = Join-Path $msvc 'bin\Hostx64\arm64\cl.exe'
$link = Join-Path $msvc 'bin\Hostx64\arm64\link.exe'
$armasm = Join-Path $msvc 'bin\Hostx64\arm64\armasm64.exe'
$wdkInc = Join-Path $KitsRoot "Include\$WdkVersion"
$wdkLib = Join-Path $KitsRoot "Lib\$WdkVersion"
if (-not (Test-Path $wdkInc)) { throw "WDK headers not found: $wdkInc" }

$defs = @(
    '/utf-8', '/D_ARM64_=1', '/DARM64=1', '/D_WIN64=1', '/DWINNT=1',
    '/D_WIN32_WINNT=0x0A00', '/DNTDDI_VERSION=0x0A000010', '/DADRENO_TARGET_UKE=1'
)
$inc = @("/I$wdkInc\km", "/I$wdkInc\km\crt", "/I$wdkInc\shared", "/I$wdkInc\ucrt", "/I$msvc\include", "/I$src", "/I$srcRoot")

$asm = Join-Path $OutDir 'smc_arm64.asm'
@'
        AREA    |.text|, CODE, READONLY, ALIGN=4
        EXPORT  A740SmcCall
A740SmcCall
        STP     x19, lr, [sp, #-16]!
        MOV     x19, x0
        LDP     x0, x1, [x19, #0]
        LDP     x2, x3, [x19, #16]
        LDP     x4, x5, [x19, #32]
        LDP     x6, x7, [x19, #48]
        SMC     #0
        STP     x0, x1, [x19, #0]
        STP     x2, x3, [x19, #16]
        STP     x4, x5, [x19, #32]
        STP     x6, x7, [x19, #48]
        LDP     x19, lr, [sp], #16
        RET
        END
'@ | Set-Content -Path $asm -Encoding ASCII

$objs = @()
$files = @('a740_sched.c', 'ddi.c', 'disp.c', 'dp.c', 'eng.c', 'hw.c', 'log.c', 'msm.c')
foreach ($f in $files) {
    $o = Join-Path $OutDir ($f -replace '\.c$', '.obj')
    Write-Host "compile $f"
    & $cl /nologo /c /kernel /Zl /GS /W3 /Oi /O2 /Zi @defs @inc "/Fo$o" "/Fd$OutDir\ext.pdb" (Join-Path $src $f)
    if ($LASTEXITCODE) { throw "cl failed $f rc=$LASTEXITCODE" }
    $objs += $o
}
& $armasm -nologo -o (Join-Path $OutDir 'smc_arm64.obj') $asm
if ($LASTEXITCODE) { throw "armasm64 failed rc=$LASTEXITCODE" }
$objs += (Join-Path $OutDir 'smc_arm64.obj')

$libs = @(
    (Join-Path $wdkLib 'km\arm64\ntoskrnl.lib'),
    (Join-Path $wdkLib 'km\arm64\hal.lib'),
    (Join-Path $wdkLib 'km\arm64\libcntpr.lib'),
    (Join-Path $wdkLib 'km\arm64\bufferoverflowfastfailk.lib'),
    (Join-Path $wdkLib 'km\arm64\ntstrsafe.lib'),
    (Join-Path $wdkLib 'km\arm64\displib.lib'),
    (Join-Path $wdkLib 'km\arm64\wdm.lib')
)
$sys = Join-Path $OutDir 'Adreno732.sys'
& $link /NOLOGO /NODEFAULTLIB /DRIVER /SUBSYSTEM:NATIVE,10.00 /MACHINE:ARM64 /ENTRY:GsDriverEntry /TSAWARE:NO /RELEASE /OPT:REF /OPT:ICF "/MAP:$OutDir\ext.map" "/OUT:$sys" @objs @libs
if ($LASTEXITCODE) { throw "link failed rc=$LASTEXITCODE" }
Write-Host ("built {0} bytes" -f (Get-Item $sys).Length)

if ($Sign) {
    if (-not $CertThumbprint) { throw '-Sign requires -CertThumbprint' }
    $signtool = Join-Path $KitsRoot "bin\$WdkVersion\x64\signtool.exe"
    & $signtool sign /fd SHA256 /sha1 $CertThumbprint $sys
    if ($LASTEXITCODE) { throw 'signtool failed' }
    Write-Host 'signed'
}
Write-Host "done: $sys"
