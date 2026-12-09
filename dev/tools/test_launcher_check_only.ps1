# Runs the isolated AST function/route, never the launcher itself.
param([Parameter(Mandatory = $true)][string]$ScriptPath,
      [string]$MissionFixtureRoot)
$ErrorActionPreference = 'Stop'
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($ScriptPath, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw "Launcher parse errors: $errors" }

# Exercise only the actual resolver, using real temporary paths supplied by the
# Python test. Never source the whole launcher or probe a DayZ installation.
if ($MissionFixtureRoot) {
    $resolver = $ast.Find({
        param($n)
        $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Resolve-Mission'
    }, $true)
    if (-not $resolver) { throw 'Missing mission resolver' }
    . ([scriptblock]::Create($resolver.Extent.Text))
    function Die($m) { throw "MISSION_ERROR: $m" }
    $MissionMap = @{ chernarus = 'dayzOffline.chernarusplus' }
    $ServerWs = Join-Path $MissionFixtureRoot 'workspace'
    $ServerInstall = Join-Path $MissionFixtureRoot 'server'
    $wsMission = Join-Path $ServerWs 'mpmissions\dayzOffline.chernarusplus'
    $installedMission = Join-Path $ServerInstall 'mpmissions\dayzOffline.chernarusplus'
    $literalMission = Join-Path $MissionFixtureRoot 'mission[dev]'
    $leaf = Join-Path $MissionFixtureRoot 'not-a-mission.cfg'
    $null = [IO.Directory]::CreateDirectory($literalMission)
    $null = [IO.Directory]::CreateDirectory((Join-Path $MissionFixtureRoot 'missiond'))
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($wsMission))
    $null = [IO.Directory]::CreateDirectory($installedMission)
    [IO.File]::WriteAllText($leaf, 'not a directory')
    [IO.File]::WriteAllText($wsMission, 'not a directory')
    try {
        $null = Resolve-Mission -M $leaf
        throw 'Resolver accepted a regular file as an absolute mission'
    }
    catch {
        if (-not $_.Exception.Message.StartsWith('MISSION_ERROR: Mission path not found:')) { throw }
    }
    if ((Resolve-Mission -M $literalMission) -cne $literalMission) {
        throw 'Resolver did not return the literal bracketed directory'
    }
    if ((Resolve-Mission -M 'chernarus') -cne $installedMission) {
        throw 'Resolver selected a workspace file over the installed directory'
    }
    [IO.File]::Delete($wsMission)
    $null = [IO.Directory]::CreateDirectory($wsMission)
    if ((Resolve-Mission -M 'chernarus') -cne $wsMission) {
        throw 'Resolver lost workspace-first precedence'
    }
    'MISSION_RESOLVER_OK'
    return
}
if ('CheckOnly' -notin $ast.ParamBlock.Parameters.Name.VariablePath.UserPath) {
    throw 'Missing CheckOnly switch'
}
$fn = $ast.Find({
    param($n)
    $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Invoke-ReadOnlyCheck'
}, $true)
if (-not $fn) { throw 'Missing isolated readonly function' }

$route = @($ast.EndBlock.Statements | Where-Object { $_ -is [System.Management.Automation.Language.IfStatementAst] -and $_.Clauses[0].Item1.Extent.Text -eq '$CheckOnly' -and $_.Extent.Text -like '*Invoke-ReadOnlyCheck*' })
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
if (@($functionCommandNames | Where-Object { $_ -notin @('Die','Test-Path','Get-Item','Get-Content','Info','Ok','Warn','Convert-CheckPath','Test-CheckFilePatchingDirective','Get-ModString','Get-ServerModString','Get-ModPathForCheck') }).Count) {
    throw "Unexpected command in read-only function: $functionCommandNames"
}

$Exe = 'fake-exe'; $Retail = $false; $WorkDrive = 'fake-drive'
$ModsDir = 'fake-mods'; $Workshop = [IO.Path]::Combine([IO.Path]::GetTempPath(), 'nexo-fake-workshop'); $Mode = 'all'
$ServerWs = 'fake-server'; $ServerProfiles = 'fake-server-profiles'
$ServerCfg = 'fake-config'; $ClientProfiles = 'fake-client-profiles'
$script:MissionPath = 'fake-mission'
$GamePath = [IO.Path]::Combine([IO.Path]::GetTempPath(), 'nexo-fake-game')
$Mod = 'synthetic'; $NoBaseMods = $true
function Join-Path { param([string]$Path,[string]$ChildPath) [IO.Path]::Combine($Path,$ChildPath) }
$paths = @{}
$paths[[IO.Path]::Combine($Workshop,'@synthetic')] = $true
$filesOnly = @{}
foreach ($p in @($Exe,$WorkDrive,$ModsDir,$Workshop,$ServerWs,$ServerProfiles,$ServerCfg,$ClientProfiles,$script:MissionPath)) {
    $paths[$p] = $true
}
$fakeLink = 'Junction'; $fakeTarget=$Workshop; $fakeTargets=$null; $fakeTargetOnly=$false; $fakeCfg = 'allowFilePatching = 1;'
function Test-Path { param([string]$LiteralPath,[string]$PathType) if ($denyPrereqs) { throw 'PREMATURE PREREQUISITE READ' }; if (-not $LiteralPath) { throw 'non-literal path' }; if ($PathType -eq 'Container' -and $filesOnly[$LiteralPath]) { return $false }; return [bool]$paths[$LiteralPath] }
function Get-Item { param([string]$LiteralPath,[switch]$Force) if ($LiteralPath -eq $ModsDir) { $targets=if($fakeTargets){$fakeTargets}else{$fakeTarget}; return [pscustomobject]@{ LinkType=$fakeLink; PSIsContainer=$true; LinkTarget=$(if(-not $fakeTargetOnly){$targets}); Target=$targets } }; if ($LiteralPath -in @($ServerWs,$ServerProfiles,$ClientProfiles)) { return [pscustomobject]@{ PSIsContainer=$true } }; throw 'unexpected Get-Item' }
function Get-Content { param([string]$LiteralPath,[switch]$Raw,[string]$ErrorAction) if ($LiteralPath -ne $ServerCfg) { throw 'unexpected Get-Content' }; $fakeCfg }
function Info($message) {}
function Ok($message) {}
function Warn($message) {}
function Die($message) { throw "CHECK_ERROR: $message" }
function Resolve-Mission { param($M) 'fake-mission' }
foreach ($helperName in @('Convert-CheckPath','Test-CheckFilePatchingDirective','Resolve-ModToken','Get-ModString','Get-ServerModString','Get-ModPathForCheck')) {
    $helper = $ast.Find({param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq $helperName},$true)
    if(-not $helper){throw "Missing helper $helperName"}
    . ([scriptblock]::Create($helper.Extent.Text))
}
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
$fakeLink='Directory'; Assert-CheckFails '*junction*'; $fakeLink='Junction'
$paths[$ServerProfiles]=$false; Assert-CheckFails $ServerProfiles; $paths[$ServerProfiles]=$true
$fakeCfg='allowFilePatching = 0;'; Assert-CheckFails '*allowFilePatching*'; $fakeCfg='allowFilePatching = 1;'
$fakeCfg=$null; Assert-CheckFails '*allowFilePatching*'; $fakeCfg='allowFilePatching = 1;'
$fakeCfg='allowFilePatching = 10;'; Assert-CheckFails '*allowFilePatching*'; $fakeCfg='allowFilePatching = 1;'
$paths[$ClientProfiles]=$false; Assert-CheckFails $ClientProfiles; $paths[$ClientProfiles]=$true

$fakeCfg="/*`nallowFilePatching = 1;`n*/`nallowFilePatching = 0;"; Assert-CheckFails '*allowFilePatching*'
$fakeCfg='allowFilePatching = 1; allowFilePatching = 0;'; Assert-CheckFails '*allowFilePatching*'
$fakeCfg='allowFilePatching = "1";'; Assert-CheckFails '*allowFilePatching*'
$fakeCfg="hostname = `"/* //`";`nallowFilePatching = 1; // comment"; Invoke-ReadOnlyCheck
$fakeCfg='allowFilePatching = 1;'
$fakeTarget=[IO.Path]::Combine([IO.Path]::GetTempPath(), 'nexo-wrong-workshop'); Assert-CheckFails '*configured Workshop*'
$fakeTarget=$Workshop
$fakeTargets=@($Workshop,$Workshop); Assert-CheckFails '*configured Workshop*'; $fakeTargets=$null
$fakeTargetOnly=$true; Invoke-ReadOnlyCheck; $fakeTargetOnly=$false

# Run the complete entry point only with blocked switches. The guard must exit before
# *any* path or mutation command. Stubs intentionally terminate if the guard is bypassed.
$denyPrereqs = $true
function Join-Path { throw 'PREMATURE PATH RESOLUTION' }
function New-Item { throw 'UNEXPECTED MUTATION' }
function Set-Content { throw 'UNEXPECTED MUTATION' }
function Add-Content { throw 'UNEXPECTED MUTATION' }
function Copy-Item { throw 'UNEXPECTED MUTATION' }
function Remove-Item { throw 'UNEXPECTED MUTATION' }
function Start-Process { throw 'UNEXPECTED PROCESS' }
function cmd { throw 'UNEXPECTED PROCESS' }
foreach ($flag in @('Build','Clean','Kill','Preflight','Retail','RunId','AdminSteamId','NoFilePatching')) {
    $params = @{ Mod='synthetic'; CheckOnly=$true }
    $params[$flag] = if ($flag -in @('RunId','AdminSteamId')) { 'synthetic-invalid' } else { $true }
    $status = @(& $ScriptPath @params 6>&1) -join "`n"
    if ($LASTEXITCODE -ne 1 -or $status -notlike "*-CheckOnly cannot be combined with:*-$flag*") {
        throw "Expected early rejection of ${flag}: $status"
    }
}
# Run the complete launcher in a synthetic workspace, with all mutators intercepted.
# No fixtures are created under these fake paths.
$fakeRoot=[IO.Path]::Combine([IO.Path]::GetTempPath(), 'nexo-stub-full')
$env:DAYZ_GAME_PATH = [IO.Path]::Combine($fakeRoot,'game')
$env:DAYZ_DIAG_PATH = [IO.Path]::Combine($env:DAYZ_GAME_PATH,'DayZDiag_x64.exe')
$env:DAYZ_WORK_DRIVE = [IO.Path]::Combine($fakeRoot,'work')
$fullTools = Split-Path -Parent $ScriptPath
$fullDev = Split-Path -Parent $fullTools
$fullServer = [IO.Path]::Combine($fullDev,'_server')
$fullClient = [IO.Path]::Combine($fullDev,'_client')
$fullMission = [IO.Path]::Combine($fakeRoot,'mission')
$fullWorkshop = [IO.Path]::Combine($env:DAYZ_GAME_PATH,'!Workshop')
foreach($p in @($env:DAYZ_DIAG_PATH,$env:DAYZ_WORK_DRIVE,$fullWorkshop,
    [IO.Path]::Combine($env:DAYZ_WORK_DRIVE,'Mods'),$fullServer,
    [IO.Path]::Combine($fullServer,'profiles'),[IO.Path]::Combine($fullServer,'serverDZ.cfg'),
    [IO.Path]::Combine($fullClient,'profiles'),$fullMission)) { $paths[$p] = $true }
$fakeTarget = $fullWorkshop
$denyPrereqs = $false
function Join-Path { param([string]$Path,[string]$ChildPath) [IO.Path]::Combine($Path,$ChildPath) }
function Resolve-Path { param([string]$LiteralPath) if ($LiteralPath -ne $fullMission) { throw "unexpected Resolve-Path" }; [pscustomobject]@{Path=$LiteralPath} }
$LASTEXITCODE = 255
foreach($name in @('@CF','@Dabs Framework','@VPPAdminTools','@synthetic')) {
    $paths[[IO.Path]::Combine($fullWorkshop,$name)] = $true
}
$success = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $success -notlike '*Check passed.*') {
    throw "Read-only launcher success failed: $success"
}
$missingExtra = [IO.Path]::Combine($fakeRoot,'missing extra mod')
$missingResult = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -ExtraMods $missingExtra -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 1 -or $missingResult -notlike "*$missingExtra*") {
    throw "CHECK_ONLY_FALSE_SUCCESS: expected missing extra failure, exit=$LASTEXITCODE output=$missingResult"
}
$absoluteGood = [IO.Path]::Combine($fakeRoot,'absolute extra with spaces')
$relativeGood = [IO.Path]::Combine($env:DAYZ_GAME_PATH,'relative extra')
$paths[$absoluteGood] = $true
$paths[$relativeGood] = $true
$success = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -ExtraMods " ; $absoluteGood ; relative extra ; " -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $success -notlike '*Check passed.*') {
    throw "Absolute and game-relative mods should pass: $success"
}
$relativeWorkshop = [IO.Path]::Combine($fullWorkshop,'relative extra')
$paths[$relativeWorkshop] = $true
$filesOnly[$relativeWorkshop] = $true
$fail = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -ExtraMods 'relative extra' -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 1 -or $fail -notlike '*relative extra*') {
    throw "Workshop file should win resolution and fail as non-directory: $fail"
}
$paths[[IO.Path]::Combine($fullWorkshop,'@CF')] = $false
$baseFail = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 1 -or $baseFail -notlike '*@CF*') {
    throw "Missing base mod should fail: $baseFail"
}
$noBaseOK = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $noBaseOK -notlike '*Check passed.*') {
    throw "Missing base mod must be ignored when disabled: $noBaseOK"
}
if ([IO.Path]::DirectorySeparatorChar -eq [char]92) {
    foreach ($incomplete in @('C:relative-mod','\relative-mod')) {
        $fail = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -ExtraMods $incomplete -Mission $fullMission 6>&1) -join "`n"
        if ($LASTEXITCODE -ne 1 -or $fail -notlike "*$incomplete*" -or $fail -notlike '*fully qualified*') {
            throw "Ambiguous Windows path must fail with guidance: $fail"
        }
    }
}
# The launcher historically reads ServerMods from a calling PowerShell scope.
# Server-only arguments belong to server/all, not to an adopting client or offline.
if ($null -ne $ExecutionContext.SessionState.PSVariable.Get('ServerMods')) {
    throw 'The missing-variable test requires ServerMods absent.'
}
$errorsBefore = $Error.Count
$lastErrorBefore = $Error[0]
$absent = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode server -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $absent -notlike '*Check passed.*' -or
    $Error.Count -ne $errorsBefore -or -not [object]::ReferenceEquals($Error[0], $lastErrorBefore)) {
    throw 'An absent ServerMods variable must not report or store an error.'
}

$missingServer = [IO.Path]::Combine($fakeRoot,'missing server-only mod')
$ServerMods = $missingServer
foreach ($modeUnderTest in @('server','all','client','offline')) {
    $reply = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode $modeUnderTest -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
    if ($modeUnderTest -in @('server','all')) {
        if ($LASTEXITCODE -ne 1 -or $reply -notlike "*$missingServer*" -or $reply -like '*Check passed.*') {
            throw "CHECK_ONLY_FALSE_SUCCESS: expected missing server-only dependency to fail in ${modeUnderTest}: $reply"
        }
    }
    elseif ($LASTEXITCODE -ne 0 -or $reply -notlike '*Check passed.*') {
        throw "Do not check -serverMod in ${modeUnderTest}: $reply"
    }
}
# An explicit null in the nearest scope overrides a missing dependency farther up.
& {
    $ServerMods = $null
    foreach ($modeUnderTest in @('server','all')) {
        $reply = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode $modeUnderTest -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
        if ($LASTEXITCODE -ne 0 -or $reply -notlike '*Check passed.*') {
            throw "A local null must shadow inherited ServerMods in ${modeUnderTest}: $reply"
        }
    }
}
$serverWorkshop = [IO.Path]::Combine($fullWorkshop,'@Server Test')
$paths[$serverWorkshop] = $true
$ServerMods = ' ; @Server Test ; ; @Server Test ; '
$Workshop = $fullWorkshop
if ((Get-ServerModString) -cne ";${serverWorkshop};;${serverWorkshop};") {
    throw 'The server-only argument must preserve order, repeated paths and empty positions.'
}
$success = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode all -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $success -notlike '*Check passed.*') {
    throw "Existing Workshop server-only directory should pass: $success"
}
$filesOnly[$serverWorkshop] = $true
$ServerMods = '@Server Test'
$fail = @(& $ScriptPath -Mod synthetic -CheckOnly -Mode server -NoBaseMods -Mission $fullMission 6>&1) -join "`n"
if ($LASTEXITCODE -ne 1 -or $fail -notlike '*@Server Test*') {
    throw "A Workshop file is not a server-only mod directory: $fail"
}
'CHECK_ONLY_OK'
