#Requires -Version 7.4
# Publishes the committed source as a tagged GitHub release. Every installed
# copy then updates itself. Raise the version in windows/version.hpp first.
[CmdletBinding()]
param(
    [string]$Work = 'C:\AI-Work\12Bar\blood\release',
    [string]$Notes = '',
    [switch]$BuildOnly
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$repo='ryanspice/12Bar'  # update.cpp accepts releases from here only
Push-Location $PSScriptRoot
try {
    $source=Get-Content -Raw -LiteralPath 'windows\version.hpp'
    $version=('MAJOR','MINOR','PATCH' | ForEach-Object {
        if ($source -notmatch "#define TB_$_ (\d+)") { throw "TB_$_ is missing from version.hpp" }
        $Matches[1]
    }) -join '.'
    $tag="v$version"
    if (!$BuildOnly) {
        if (git status --porcelain) { throw 'Commit or put away your changes first.' }
        if ((git branch --show-current) -ne 'main') { throw 'Release from main.' }
        if (git ls-remote --tags origin "refs/tags/$tag") { throw "$tag is already published. Raise the version in windows/version.hpp." }
    }
    & pwsh -NoProfile -File .\build.ps1 -Work $Work
    $built=(Get-Item -LiteralPath "$Work\12Bar-Blood.exe").VersionInfo.FileVersion
    if ($built -ne $version) { throw "The build says $built, not $version." }
    $ready=Start-Process -FilePath "$Work\12Bar-Blood.exe" -ArgumentList '--ready' -WorkingDirectory $Work -PassThru
    if (!$ready.WaitForExit(20000) -or $ready.ExitCode -ne 0) { throw 'The build does not start, so no installed copy would accept it.' }

    # An updater that cannot read GitHub would strand every copy that has it.
    $live=[IO.Directory]::CreateDirectory("$Work\live-$(Get-Date -Format yyyyMMdd-HHmmss)").FullName
    $check=Start-Process -FilePath "$Work\12Bar-Blood.exe" -ArgumentList '--update-check' -WorkingDirectory $live -PassThru
    if (!$check.WaitForExit(120000) -or $check.ExitCode -ne 0) { throw "The update check failed. See $live\update.txt" }
    Get-Content -LiteralPath "$live\update.txt"

    # The updater reads the first two. The zip is for a first install.
    $zip="$Work\12Bar-Blood-$tag.zip"
    Compress-Archive -Force -DestinationPath $zip -LiteralPath "$Work\12Bar-Blood.exe","$Work\twelve.dll","$PSScriptRoot\THIRD-PARTY.txt"
    $files="$Work\12Bar-Blood.exe","$Work\twelve.dll",$zip
    Get-FileHash -LiteralPath $files | Format-Table Hash,@{n='File';e={Split-Path -Leaf $_.Path}} | Out-String -Width 160
    if ($BuildOnly) { return }

    git tag -a $tag -m "12Bar Blood $version"
    git push origin main $tag
    $text=if ($Notes) { '--notes',$Notes } else { ,'--generate-notes' }
    gh release create $tag @files --repo $repo --verify-tag --latest --title "12Bar Blood $version" @text
} finally { Pop-Location }
