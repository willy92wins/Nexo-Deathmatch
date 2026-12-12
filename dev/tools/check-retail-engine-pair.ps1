#Requires -Version 7.0
<#
.SYNOPSIS
  Optional, read-only preflight for a local retail client and server pair.
.DESCRIPTION
  Run against the two exact local executables selected for an isolated test.
  Entry point: pwsh -NoProfile -File check-retail-engine-pair.ps1 -ClientPath C:\...\DayZ_x64.exe -ServerPath C:\...\DayZServer_x64.exe
  Exit 0: reported file versions match. Exit 1: mismatch. Exit 2: unknown.
  No Steam build IDs are compared. This is not a game test or authentication
  of either executable; it says nothing about the launch route or loaded PBOs.
  DayZDiag is not supported by this preflight.
#>
param([string]$ClientPath, [string]$ServerPath)

function ConvertTo-RetailEngineVersion([string]$FileVersion) {
    if ($FileVersion -cnotmatch '\A[0-9]{1,5}(?:\.[0-9]{1,5}){3}\z') { return }
    $parts = @($FileVersion.Split('.') | ForEach-Object { [int]$_ })
    if ($parts[0] -eq 0 -or ($parts | Where-Object { $_ -gt 65535 })) { return }
    [version]::new($parts[0], $parts[1], $parts[2], $parts[3])
}

function Get-RetailPairVerdict([string]$ClientVersion, [string]$ServerVersion) {
    $client = ConvertTo-RetailEngineVersion $ClientVersion
    $server = ConvertTo-RetailEngineVersion $ServerVersion
    if ($null -eq $client -or $null -eq $server) { return 2 }
    if ($client -eq $server) { return 0 }
    return 1
}

# This is the only resource-reading boundary; the hook is not a CLI option.
function Get-RetailVersionInfo([string]$Path) {
    [Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
}

function Read-RetailVersion([string]$LiteralPath, [string]$ExpectedLeaf, [string]$ExpectedOriginal) {
    if ($LiteralPath -notmatch '\A[A-Za-z]:[\\/][^:]+\z') { return }
    try {
        $full = [IO.Path]::GetFullPath($LiteralPath)
        if ([IO.Path]::GetFileName($full) -ne $ExpectedLeaf) { return }
        $drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($full))
        if ($drive.DriveType -notin @('Fixed', 'Removable', 'Ram')) { return }
        $item = Get-Item -LiteralPath $full -ErrorAction Stop
        if ($item -isnot [IO.FileInfo] -or
            ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { return }
        $info = Get-RetailVersionInfo $full
        if ($info.OriginalFilename -ne $ExpectedOriginal) { return }
        $version = ConvertTo-RetailEngineVersion $info.FileVersion
        if ($null -eq $version -or
            $version -ne [version]::new($info.FileMajorPart, $info.FileMinorPart,
                                        $info.FileBuildPart, $info.FilePrivatePart)) { return }
        $version.ToString()
    } catch { return }
}

function Invoke-RetailPairCheck([string]$ClientPath, [string]$ServerPath) {
    $client = Read-RetailVersion $ClientPath 'DayZ_x64.exe' 'DayZClientSteam'
    $server = Read-RetailVersion $ServerPath 'DayZServer_x64.exe' 'DayZServerSteam'
    $code = Get-RetailPairVerdict $client $server
    $message = switch ($code) {
        0 { "SAME_VERSION client=$client server=$server" }
        1 { "MISMATCH client=$client server=$server" }
        2 {
            $safeClient = if ($null -eq $client) { 'unknown' } else { $client }
            $safeServer = if ($null -eq $server) { 'unknown' } else { $server }
            "UNKNOWN_VERSION client=$safeClient server=$safeServer"
        }
    }
    [pscustomobject]@{ Code = $code; Message = $message }
}

if ($MyInvocation.InvocationName -eq '.') { return }
$result = Invoke-RetailPairCheck $ClientPath $ServerPath
Write-Output $result.Message
exit $result.Code
