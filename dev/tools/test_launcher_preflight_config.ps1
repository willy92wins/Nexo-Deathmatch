param([Parameter(Mandatory)][string]$Launcher)
$ErrorActionPreference='Stop'
$source=[IO.File]::ReadAllText($Launcher)
$tokens=$null; $errors=$null
$ast=[System.Management.Automation.Language.Parser]::ParseInput($source,[ref]$tokens,[ref]$errors)
if ($errors.Count) { throw [string]$errors[0] }
foreach ($name in @('Test-CheckFilePatchingDirective','Invoke-Preflight')) {
    $nodes=@($ast.FindAll({param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq $name},$true))
    if ($nodes.Count -ne 1) { throw "expected one function: $name" }
    $commands=$nodes[0].FindAll({param($n) $n -is [System.Management.Automation.Language.CommandAst]},$true)
    foreach ($cmd in $commands) {
        if ($cmd.GetCommandName() -notin @('Info','Ok','Warn','Die','Test-Path','Get-Item','Get-Content','Test-CheckFilePatchingDirective','cmd','Out-Null','New-Item','New-ServerCfg','Initialize-VppSuperadmin')) {
            throw ('unexpected command: '+$cmd.Extent.Text)
        }
    }
    . ([scriptblock]::Create($nodes[0].Extent.Text))
}
function Info($message) {}
function Ok($message) {}
function Warn($message) {}
function Die($message) { throw [InvalidOperationException]::new("PREFLIGHT_REFUSAL: $message") }
function Test-Path($Path) { return $Path -in @($Exe,$WorkDrive,$ModsDir,$ServerWs,$ServerProfiles,$ServerCfg,$ClientProfiles) }
function Get-Item($Path,[switch]$Force) {
    if ($Path -ne $ModsDir) { throw "unexpected lookup: $Path" }
    [pscustomobject]@{LinkType='Junction'}
}
function Get-Content($Path,$LiteralPath,[switch]$Raw,$ErrorAction) {
    if (-not $Raw -or ($Path -ne $ServerCfg -and $LiteralPath -ne $ServerCfg)) { throw "unexpected read" }
    return $script:fixtureText
}
function New-Item { throw 'must not write' }
function New-ServerCfg { throw 'must not generate config' }
function cmd { throw 'must not spawn a process' }
function Initialize-VppSuperadmin { $script:initializes++ }

$Exe='Z:\fixture\DayZDiag_x64.exe'; $WorkDrive='Z:\fixture'; $ModsDir='Z:\fixture\Mods'; $Workshop='Z:\fixture\Workshop'
$ServerWs='Z:\fixture\server'; $ServerProfiles='Z:\fixture\server\profiles'; $ServerCfg='Z:\fixture\server\serverDZ.cfg'
$ClientProfiles='Z:\fixture\client'
$Mode='server'; $Retail=$false; $Build=$false; $Clean=$false
$fixtures=@(
    @{Name='active one'; Text='allowFilePatching = 1;'; Good=$true},
    @{Name='valid with quoted host and trailing comment'; Text=('hostname = "/* //";' + [Environment]::NewLine + 'allowFilePatching = 1; // comment'); Good=$true},
    @{Name='zero'; Text='allowFilePatching = 0;'; Good=$false},
    @{Name='ten'; Text='allowFilePatching = 10;'; Good=$false},
    @{Name='one only in a comment'; Text=('/* allowFilePatching = 1; */' + [Environment]::NewLine + 'allowFilePatching = 0;'); Good=$false},
    @{Name='one only inside hostname'; Text=('hostname = "allowFilePatching = 1";' + [Environment]::NewLine + 'allowFilePatching = 0;'); Good=$false},
    @{Name='duplicate assignment'; Text='allowFilePatching = 1; allowFilePatching = 0;'; Good=$false},
    @{Name='missing semicolon'; Text='allowFilePatching = 1'; Good=$false}
)
foreach ($Mode in @('server', 'client', 'all')) {
    foreach ($case in $fixtures) {
        $script:fixtureText=$case.Text
        $script:initializes=0
        if ((Test-CheckFilePatchingDirective -Text $case.Text) -ne $case.Good) { throw "invalid oracle: $($case.Name)" }
        $allowed=$true
        try { Invoke-Preflight } catch {
            if ($_.Exception.Message -notlike 'PREFLIGHT_REFUSAL:*') { throw }
            $allowed=$false
        }
        $want=$case.Good
        if ($allowed -ne $want -or $script:initializes -ne [int]$want) {
            throw "Mode $Mode, $($case.Name): expected allow=$want but got $allowed"
        }
    }
}
Write-Output ('PREFLIGHT_CONFIG_OK {0} cases' -f (3 * $fixtures.Count))