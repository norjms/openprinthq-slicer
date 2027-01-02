# The Windows build on our own build machine, the VM on alice: the steps of .github/workflows/openprinthq-windows.yml.
#   windows_vm.ps1 -Commit SHA [-Next 0.2.2] [-Programs]     builds, tests, installs, starts and removes that commit
#   windows_vm.ps1 -Practice -From INSTALLER -Shelf FOLDER    updates INSTALLER's version to each one in FOLDER, in order
# What comes out is in WORK\out: the installer, with -Next one of the same code that calls itself that version, and with
# -Programs windows-programs.zip for sign_windows.sh. Everything compiles anew, unless -Keep goes on from the last build. The libraries stay until deps/ or the compiler
# changes. The machine has what GitHub's has, Visual Studio 2026 with its clang-cl. No key is ever here. Don't run it on a computer where somebody uses the
# app: it removes the installed one, and the practice edits the hosts file while it runs.
param([string]$Commit, [string]$Next, [switch]$Programs, [switch]$Keep, [switch]$Practice, [string]$From, [string]$Shelf,
      [string]$Work = 'C:\ophq\nightly', [string]$Url = 'https://github.com/norjms/openprinthq-slicer.git', [int]$Jobs = 20)
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
$src = "$Work\src"; $out = "$Work\out"; $conf = "$env:APPDATA\OpenPrintHQ"; $kept = "$Work\OpenPrintHQ.kept"
$env:Path = 'C:\Program Files\CMake\bin;C:\Program Files\Git\cmd;C:\Tools\ninja;C:\Program Files (x86)\NSIS;' + $env:Path

function Step([string]$name, [scriptblock]$what) {
  $began = Get-Date; "== $name, $($began.ToString('HH:mm:ss'))"
  $global:LASTEXITCODE = 0
  # What a program writes to its error stream is not a failure; its exit code is.
  $ErrorActionPreference = 'Continue'; & $what 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE) { "FAILED: $name ended with $LASTEXITCODE"; exit 1 }
  "== $name done, $([math]::Round(((Get-Date) - $began).TotalMinutes, 1)) min"
}
function Listed { @(Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*' -EA 0 | Where-Object DisplayName -like 'OpenPrintHQ*') }
function Remove-App {
  foreach ($app in Listed) {
    $at = "$($app.InstallLocation)".Trim('"').TrimEnd('\'); if (-not $at) { continue }
    Get-Process | Where-Object { $_.Path -and $_.Path.StartsWith("$at\") } | Stop-Process -Force
    if (Test-Path "$at\uninstall.exe") { Start-Process "$at\uninstall.exe" -Wait -ArgumentList '/S', "_?=$at"; "removed $($app.DisplayVersion) from $at" }
  }
}
# The settings of whoever used the app here before wait beside the work, and go back whatever happens.
function Hide-Settings { $script:hidden = $true; if ((Test-Path $conf) -and -not (Test-Path $kept)) { Move-Item $conf $kept } elseif (Test-Path $conf) { Remove-Item -Recurse -Force $conf } }
function Restore-Settings { if (Test-Path $conf) { Remove-Item -Recurse -Force $conf }; if (Test-Path $kept) { Move-Item $kept $conf } }

New-Item -ItemType Directory -Force $Work | Out-Null
try {
  if ($Practice) {
    Remove-App; Hide-Settings
    $steps = (Get-ChildItem $Shelf -Directory | Sort-Object { [version]$_.Name } | ForEach-Object { "to=$($_.Name)" }) -join ','
    $python = "$src\build\src\Release\python\python.exe"
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$src\scripts\openprinthq\check\update_windows.ps1" -From $From -Shelf $Shelf -Python $python -Steps $steps
    $code = $LASTEXITCODE
    if ($code) {
      New-Item -ItemType Directory -Force "$out\practice-logs" | Out-Null
      Copy-Item "$conf\log\*", "$env:TEMP\ophq-practice-*\*.log" "$out\practice-logs" -EA 0
      "FAILED: the practice ended with $code"; exit 1
    }
    "RESULT ok"; exit 0
  }

  if ($Commit -notmatch '^[0-9a-f]{40}$') { 'FAILED: -Commit is a whole commit id'; exit 1 }
  if ($Next -and $Next -notmatch '^\d+\.\d+\.\d+$') { 'FAILED: a version is three numbers'; exit 1 }
  if (Test-Path $out) { Remove-Item -Recurse -Force $out }; New-Item -ItemType Directory $out | Out-Null
  Step 'The code' {
    if (-not (Test-Path "$src\.git")) { git init -q $src; git -C $src remote add origin $Url }
    Set-Location $src; $env:GIT_TERMINAL_PROMPT = '0'
    git -c core.longpaths=true fetch -q --depth 1 origin $Commit; if ($LASTEXITCODE) { return }
    git -c core.longpaths=true checkout -q --force --detach $Commit; if ($LASTEXITCODE) { return }
    git log -1 --format='%H %s'
  }
  Set-Location $src
  # In the source folder, because their patches are applied from there. made-from says which code they belong to.
  $deps = "$src\deps\build"; $code = "$(git rev-parse HEAD:deps) $(git rev-parse HEAD:build_win.bat) $(& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationVersion)"
  if ((Get-Content "$deps\made-from" -EA 0) -ne $code) {
    Step 'The libraries' {
      if (Test-Path $deps) { Remove-Item -Recurse -Force $deps }
      .\build_win.bat -d --arch x64 --deps-dir $deps -x -l -j $Jobs
      if (-not $LASTEXITCODE) {
        Get-ChildItem "$deps\*" -Exclude OrcaSlicer_dep | Remove-Item -Recurse -Force -EA 0
        Set-Content "$deps\made-from" $code; $global:LASTEXITCODE = 0
      }
    }
  }
  if ((Test-Path build) -and -not $Keep) { Remove-Item -Recurse -Force build }
  $version = (Select-String version.inc -Pattern 'set\(OPHQ_VERSION "(.+)"\)').Matches[0].Groups[1].Value
  Step "$version with its tests and the installer" {
    $env:ORCA_BUILD_TIMESTAMP = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    .\build_win.bat -s --tests -i --installer --arch x64 --build-dir build --deps-dir $deps -x -l -j $Jobs
  }
  # One of them looks at what a window paints, and nothing paints on a machine where nobody is signed in.
  Step 'Unit tests' { ctest --test-dir build/tests -C Release --output-on-failure -j 8 -E '^Group-box repainting preserves visible controls' }
  Remove-App; Hide-Settings
  Step 'Install, start and remove it' {
    $ErrorActionPreference = 'Stop'
    $setup = @(Get-ChildItem build -Filter 'OpenPrintHQ_Windows_Installer_V*_x64.exe')
    if ($setup.Count -ne 1) { throw "installers found: $($setup.Name)" }
    $dir = "$Work\app"; if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    $p = Start-Process $setup[0].FullName -Wait -PassThru -ArgumentList '/S', "/D=$dir"
    if ($p.ExitCode) { throw "the installer ended with $($p.ExitCode)" }
    $exe = "$dir\openprinthq.exe"
    if (-not (Test-Path $exe)) { throw 'the app is not where it was installed' }
    cmd /c "`"$exe`" --help 2>&1" | Select-Object -First 3
    if ($LASTEXITCODE) { throw "the app did not start: $LASTEXITCODE" }
    $listed = Listed
    if ("$($listed.DisplayVersion)" -ne $version -or $setup[0].Name -ne "OpenPrintHQ_Windows_Installer_V${version}_x64.exe") { throw "version $version, but Windows lists '$($listed.DisplayVersion)' and the file is $($setup[0].Name)" }
    Get-ChildItem $dir -Recurse -Include *.exe, *.dll, *.pyd | ForEach-Object {
      $i = $_.VersionInfo
      [pscustomobject]@{ File = $_.FullName.Substring($dir.Length + 1); Maker = $i.CompanyName; Product = $i.ProductName; Version = $i.FileVersion; License = $i.LegalCopyright }
    } | Export-Csv "$out\parts.csv" -NoTypeInformation
    Start-Process "$dir\uninstall.exe" -Wait -ArgumentList '/S', "_?=$dir"
    if (Test-Path $exe) { throw 'the app is still there after it was removed' }
    Move-Item $setup[0].FullName $out
  }
  if ($Programs) { Step 'The programs in it, to be signed' { Push-Location build\installer-stage; & "$env:SystemRoot\System32\tar.exe" -a -c -f "$out\windows-programs.zip" *; Pop-Location } }
  if ($Next) {
    Step "$Next, the version after it" {
      $was = [IO.File]::ReadAllText("$src\version.inc")
      [IO.File]::WriteAllText("$src\version.inc", ($was -replace 'set\(OPHQ_VERSION "[^"]+"', "set(OPHQ_VERSION `"$Next`""))
      .\build_win.bat -s -i --installer --arch x64 --build-dir build --deps-dir $deps -x -l -j $Jobs
      $code = $LASTEXITCODE; [IO.File]::WriteAllText("$src\version.inc", $was); $global:LASTEXITCODE = $code
      if (-not $code) { Move-Item "build\OpenPrintHQ_Windows_Installer_V${Next}_x64.exe" $out }
    }
  }
  Get-ChildItem $out -Filter *.exe | ForEach-Object { "$((Get-FileHash $_.FullName).Hash.ToLower())  $($_.Name)" }
  'RESULT ok'
} catch { "FAILED: $_"; $_.ScriptStackTrace; exit 1 }
finally { if ($script:hidden) { Remove-App; Restore-Settings } }
