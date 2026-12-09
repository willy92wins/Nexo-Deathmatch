#Requires -Version 7.0
$ErrorActionPreference = 'Stop'
$check = Join-Path $PSScriptRoot 'check-retail-engine-pair.ps1'
. $check

$cases = @(
    @('1.30.164.423', '1.30.164.423', 0),
    @('1.30.164.446', '1.30.164.423', 1),
    @('1.30.164.423', '1.30.164.446', 1),
    @($null, '1.30.164.423', 2),
    @('1.30.164.423', '', 2),
    @('1.30.164.446 extra', '1.30.164.446 extra', 2),
    @('1.30.164446.90', '1.30.164446.90', 2),
    @('0.0.0.0', '0.0.0.0', 2),
    @('1.30.164.65536', '1.30.164.65536', 2),
    @( ('1.30.164.1' + [char]10), '1.30.164.1', 2),
    @('1.30.164.0446', '1.30.164.446', 0)
)
foreach ($case in $cases) {
    $outcome = Get-RetailPairVerdict $case[0] $case[1]
    if ($outcome -ne $case[2]) { throw "Expected $($case[2]), got $outcome for $($case[0])/$($case[1])" }
}

$command = (Get-Process -Id $PID).Path
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('nexo-pair-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $scratch
try {
    $client = Join-Path $scratch 'DayZ_x64.exe'
    $server = Join-Path $scratch 'DayZServer_x64.exe'
    $diag = Join-Path $scratch 'DayZDiag_x64.exe'
    $missing = & $command -NoProfile -File $check -ClientPath $client -ServerPath $server
    if ($LASTEXITCODE -ne 2 -or $missing -ne 'UNKNOWN_VERSION client=unknown server=unknown') {
        throw 'Missing paths did not clearly return unknown'
    }
    foreach ($f in @($client, $server, $diag)) { [IO.File]::WriteAllText($f, 'not a PE file') }
    $fake = & $command -NoProfile -File $check -ClientPath $client -ServerPath $server
    if ($LASTEXITCODE -ne 2 -or $fake -ne 'UNKNOWN_VERSION client=unknown server=unknown') {
        throw 'Unversioned files were not rejected'
    }
    $wrongRole = & $command -NoProfile -File $check -ClientPath $server -ServerPath $diag
    if ($LASTEXITCODE -ne 2 -or $wrongRole -ne 'UNKNOWN_VERSION client=unknown server=unknown') {
        throw 'Wrong retail roles were not rejected'
    }

    # Keep path/leaf checks real. Only stub the resource read: these placeholders
    # are not executables and the verdict does not depend on Steam being present.
    $clientInfo = [pscustomobject]@{
        OriginalFilename = 'DayZClientSteam'; FileVersion = '1.30.164.446'
        FileMajorPart = 1; FileMinorPart = 30; FileBuildPart = 164; FilePrivatePart = 446
    }
    $serverInfo = [pscustomobject]@{
        OriginalFilename = 'DayZServerSteam'; FileVersion = '1.30.164.446'
        FileMajorPart = 1; FileMinorPart = 30; FileBuildPart = 164; FilePrivatePart = 446
    }
    $script:ResourceReads = [Collections.Generic.List[string]]::new()
    function Get-RetailVersionInfo([string]$Path) {
        $script:ResourceReads.Add($Path)
        if ($Path -ceq $client) { return $clientInfo }
        if ($Path -ceq $server) { return $serverInfo }
        throw "Unexpected test resource: $Path"
    }
    $same = Invoke-RetailPairCheck $client $server
    if ($same.Code -ne 0 -or $same.Message -cne 'SAME_VERSION client=1.30.164.446 server=1.30.164.446') {
        throw 'Two valid matching retail resources must return same/version 0'
    }
    $clientInfo.OriginalFilename = 'DayZServerSteam'
    $unknown = Invoke-RetailPairCheck $client $server
    if ($unknown.Code -ne 2 -or $unknown.Message -cne 'UNKNOWN_VERSION client=unknown server=1.30.164.446') {
        throw 'Correct leaf but wrong metadata role must return unknown/version 2'
    }
    if (($script:ResourceReads -join '|') -cne (@($client, $server, $client, $server) -join '|')) {
        throw 'Both input resources must reach the adapter in each check'
    }
} finally {
    foreach ($f in @($client, $server, $diag)) {
        if (Test-Path -LiteralPath $f -PathType Leaf) { Remove-Item -LiteralPath $f }
    }
    [IO.Directory]::Delete($scratch)
}
"Retail engine pair tests: $($cases.Count) comparisons and 3 CLI controls and 2 resource-adapter controls passed."
