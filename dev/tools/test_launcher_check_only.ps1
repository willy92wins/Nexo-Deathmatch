# Runs the isolated AST function/route, never the launcher itself.
param([Parameter(Mandatory = $true)][string]$ScriptPath)
$ErrorActionPreference = 'Stop'
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($ScriptPath, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw "Launcher parse errors: $errors" }
if ('CheckOnly' -notin $ast.ParamBlock.Parameters.Name.VariablePath.UserPath) {
    throw 'Missing CheckOnly switch'
}
$fn = $ast.Find({
    param($n)
    $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Invoke-ReadOnlyCheck'
}, $true)
if (-not $fn) { throw 'Missing isolated readonly function' }

$route = @($ast.EndBlock.Statements | Where-Object { $_ -is [System.Management.Automation.Language.IfStatementAst] -and $_.Clauses[0].Item1.Extent.Text -eq '$CheckOnly' })
$stop = @($ast.EndBlock.Statements | Where-Object { $_ -is [System.Management.Automation.Language.IfStatementAst] -and $_.Clauses[0].Item1.Extent.Text -eq '$Kill' })
if ($route.Count -ne 1 -or $stop.Count -ne 1 -or $route[0].Extent.StartOffset -ge $stop[0].Extent.StartOffset) {
    throw 'Read-only route must precede stop/setup logic'
}
$routeCommandNames = @($route[0].FindAll({
    param($n) $n -is [System.Management.Automation.Language.CommandAst]
}, $true) | ForEach-Object { $_.GetCommandName() })
if (@($routeCommandNames | Where-Object { $_ -notin @('Die','Resolve-Mission','Invoke-ReadOnlyCheck','Info') }).Count) {
    throw "Unexpected command in read-only route: $routeCommandNames"
}
$functionCommandNames = @($fn.FindAll({
    param($n) $n -is [System.Management.Automation.Language.CommandAst]
}, $true) | ForEach-Object { $_.GetCommandName() })
if (@($functionCommandNames | Where-Object { $_ -notin @('Die','Test-Path','Get-Item','Get-Content','Info','Ok','Warn') }).Count) {
    throw "Unexpected command in read-only function: $functionCommandNames"
}

$Exe = 'fake-exe'; $Retail = $false; $WorkDrive = 'fake-drive'
$ModsDir = 'fake-mods'; $Workshop = 'fake-workshop'; $Mode = 'all'
$ServerWs = 'fake-server'; $ServerProfiles = 'fake-server-profiles'
$ServerCfg = 'fake-config'; $ClientProfiles = 'fake-client-profiles'
$script:MissionPath = 'fake-mission'
$paths = @{}
foreach ($p in @($Exe,$WorkDrive,$ModsDir,$Workshop,$ServerWs,$ServerProfiles,$ServerCfg,$ClientProfiles,$script:MissionPath)) {
    $paths[$p] = $true
}
$script:fakeLink = 'Junction'; $script:fakeCfg = 'allowFilePatching = 1;'
function Test-Path { param([string]$LiteralPath,[string]$PathType) if (-not $LiteralPath) { throw 'non-literal path' }; return [bool]$paths[$LiteralPath] }
function Get-Item { param([string]$LiteralPath,[switch]$Force) if ($LiteralPath -eq $ModsDir) { return [pscustomobject]@{ LinkType=$script:fakeLink; PSIsContainer=$true } }; if ($LiteralPath -in @($ServerWs,$ServerProfiles,$ClientProfiles)) { return [pscustomobject]@{ PSIsContainer=$true } }; throw 'unexpected Get-Item' }
function Get-Content { param([string]$LiteralPath,[switch]$Raw,[string]$ErrorAction) if ($LiteralPath -ne $ServerCfg) { throw 'unexpected Get-Content' }; $script:fakeCfg }
function Info($message) {}
function Ok($message) {}
function Warn($message) {}
function Die($message) { throw "CHECK_ERROR: $message" }
function Resolve-Mission { param($M) 'fake-mission' }
. ([scriptblock]::Create($fn.Extent.Text))
Invoke-ReadOnlyCheck
function Assert-CheckFails {
    param([string]$Pattern)
    try { Invoke-ReadOnlyCheck } catch {
        if ($_.Exception.Message -like "CHECK_ERROR: *$Pattern*") { return }
        throw
    }
    throw "Expected check to fail for $Pattern"
}
$paths[$ModsDir]=$false; Assert-CheckFails $ModsDir; $paths[$ModsDir]=$true
$script:fakeLink='Directory'; Assert-CheckFails '*junction*'; $script:fakeLink='Junction'
$paths[$ServerProfiles]=$false; Assert-CheckFails $ServerProfiles; $paths[$ServerProfiles]=$true
$script:fakeCfg='allowFilePatching = 0;'; Assert-CheckFails '*allowFilePatching*'; $script:fakeCfg='allowFilePatching = 1;'
$script:fakeCfg=$null; Assert-CheckFails '*allowFilePatching*'; $script:fakeCfg='allowFilePatching = 1;'
$script:fakeCfg='allowFilePatching = 10;'; Assert-CheckFails '*allowFilePatching*'; $script:fakeCfg='allowFilePatching = 1;'
$paths[$ClientProfiles]=$false; Assert-CheckFails $ClientProfiles; $paths[$ClientProfiles]=$true

# Exercise forbidden combinations without running any outer script statements.
$CheckOnly=$true; $Mission='mock'
$Build=$false; $Clean=$false; $Kill=$false; $Preflight=$false; $RunId=''; $AdminSteamId=''
foreach ($flag in @('Build','Clean','Kill','Preflight','Retail','RunId','AdminSteamId')) {
    $old=Get-Variable -Name $flag -ValueOnly
    Set-Variable -Name $flag -Value $(if ($old -is [bool]) {$true} else {'synthetic-invalid'})
    $failed=$false
    try {
        # Replace only the isolated exit-on-success with an exception; it cannot end the harness.
        & ([scriptblock]::Create(($route[0].Extent.Text -replace '\bexit\s+0\b', "throw 'UNEXPECTED_SUCCESS'")))
    } catch {
        if ($_.Exception.Message -notlike 'CHECK_ERROR: *') { throw }
        $failed=$true
    } finally { Set-Variable -Name $flag -Value $old }
    if (-not $failed) { throw "Expected CheckOnly to reject $flag" }
}
'CHECK_ONLY_OK'
