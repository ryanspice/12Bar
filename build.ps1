#Requires -Version 7.4
# Use a child pwsh for an isolated MSVC environment.
[CmdletBinding()]
param(
    [string]$Work = 'C:\AI-Work\12Bar\blood\12BAR-BLOOD',
    [string]$Kit = 'C:\AI-Work\tools\blood-0.0.25',
    [string]$LLVM = 'B:\Dev\emsdk\upstream\bin',
    [string]$WebView = "$env:USERPROFILE\.nuget\packages\microsoft.web.webview2\1.0.3719.77\build\native",
    [ValidateSet('All','Core','Host','Verify','Test')][string]$Action = 'All'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$work = [IO.Directory]::CreateDirectory($Work).FullName
$env:TEMP=$env:TMP=$work
$env:BLOOD_CC="$LLVM\clang.exe"
$cc="$Kit\bin\blood.exe"
if (!(Get-Command cl.exe -ErrorAction Ignore)) {
    & 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
}
if (!(Test-Path "$LLVM\lld-link.exe") -and !(Test-Path "$work\lld-link.exe")) {
    Copy-Item -LiteralPath "$LLVM\lld.exe" -Destination "$work\lld-link.exe"
}
$env:PATH="$LLVM;$work;$env:PATH"
Push-Location $PSScriptRoot
try {
    if ($Action -in 'Core','All','Test') {
        & $cc --version
        # Tape needs VM execution while guard needs native.
        & $cc test --skip-tag vm --engine native --release --guard
        & $cc test --tag vm --engine vm --trials 180
        if ($Action -eq 'Test') { return }
        & $cc check
        & $cc lint
        & $cc build twelve.main --release --emit cdylib --emit-header "$work\twelve.h" -o "$work\twelve.dll"
        $ids = foreach ($line in Get-Content -LiteralPath '.\contract.blood') {
            if ($line -match '^pub const (\w+): i32 = (-?\d+)$') { "    K_$($Matches[1]) = $($Matches[2])," }
        }
        @('#pragma once','enum Command : int {') + $ids + @('};') | Set-Content -Encoding ascii -LiteralPath "$work\commands.h"
        if ($Action -eq 'Core') { return }
    }
    Set-Location $work
    if ($Action -ne 'Verify') {
        & rc.exe /nologo "/fo$work\12bar.res" "/i$PSScriptRoot\assets" "$PSScriptRoot\windows\app.rc"
        $sources = Get-ChildItem -LiteralPath "$PSScriptRoot\windows" -Filter '*.cpp' | Sort-Object Name
        & cl.exe /nologo /std:c++20 /Zc:__cplusplus /utf-8 /permissive- /EHsc /O2 /MT /W4 /WX /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN "/I$work" "/external:I$WebView\include" /external:W0 @($sources.FullName) /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'" /OUT:12Bar-Blood.exe 12bar.res twelve.lib user32.lib gdi32.lib msimg32.lib shell32.lib comctl32.lib advapi32.lib ole32.lib oleaut32.lib dwmapi.lib windowscodecs.lib d2d1.lib dwrite.lib shlwapi.lib uuid.lib windowsapp.lib shcore.lib propsys.lib iphlpapi.lib ws2_32.lib wlanapi.lib version.lib crypt32.lib "$WebView\x64\WebView2LoaderStatic.lib"
        if ($Action -eq 'Host') { return }
    }
    $test=[IO.Directory]::CreateDirectory("$work\verify-$(Get-Date -Format yyyyMMdd-HHmmss-fff)").FullName
    $p=Start-Process -FilePath "$work\12Bar-Blood.exe" -WorkingDirectory $test -ArgumentList '--verify' -WindowStyle Hidden -PassThru
    if (!$p.WaitForExit(45000)) { throw "Verification timed out, inspect PID $($p.Id)" }
    if (Test-Path "$test\verification.txt") { Get-Content "$test\verification.txt" }
    if ($p.ExitCode -ne 0 -or !(Test-Path "$test\pass.txt")) { throw "Verification failed ($($p.ExitCode)) in $test" }
    Write-Output "Verified $work\12Bar-Blood.exe with $test"
} finally { Pop-Location }
