# update_windows.ps1 -From INSTALLER -Shelf FOLDER -Python PYTHON.EXE [-Steps to=0.1.7,...]
# Practices updates with the real app on a Windows computer that is only for tests: GitHub's own, or a build machine. It
# puts a stand-in for github.com in the hosts file and its certificate in the store, and takes both out at the end. The
# app must have no settings there (%APPDATA%\OpenPrintHQ). SHELF is as in update_linux.sh. fresh.py runs first.
# "settings" as the first step runs settings_app.py instead of update_app.py.
param([Parameter(Mandatory)][string]$From, [string]$Shelf, [Parameter(Mandatory)][string]$Python, [string]$Steps)
$ErrorActionPreference = 'Continue'
$conf = "$env:APPDATA\OpenPrintHQ"
if (Test-Path $conf) { "$conf is there already"; exit 2 }
$dir = Join-Path $env:TEMP ('ophq-practice-' + [guid]::NewGuid().ToString('N').Substring(0, 6)); New-Item -ItemType Directory "$dir\releases", "$dir\tls" | Out-Null
$hosts = "$env:SystemRoot\System32\drivers\etc\hosts"; $was = Get-Content $hosts -Raw; $code = 1; $ca = $null; $web = $null
$openssl = 'C:\Program Files\Git\usr\bin\openssl.exe'; if (-not (Test-Path $openssl)) { $openssl = (Get-Command openssl).Source }   # Strawberry Perl's, first in the path on a build machine, looks for its settings on a drive Z:
function Listed { Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*' -EA 0 | ? DisplayName -like 'OpenPrintHQ*' | select -First 1 }
try {
  $p = Start-Process $From -ArgumentList '/S' -Wait -PassThru; if ($p.ExitCode) { "the installer ended with $($p.ExitCode)"; exit 1 }
  $root = (Listed).InstallLocation.Trim('"').TrimEnd('\'); $exe = "$root\openprinthq.exe"; "installed $((Listed).DisplayVersion) in $root"
  Push-Location "$dir\tls"
  & $openssl req -x509 -newkey rsa:2048 -nodes -days 3 -subj '/CN=practice CA' -keyout ca.key -out ca.pem 2>&1 | Out-File "$dir\openssl.log" -Append
  & $openssl req -newkey rsa:2048 -nodes -subj '/CN=github.com' -keyout srv.key -out srv.csr 2>&1 | Out-File "$dir\openssl.log" -Append
  [IO.File]::WriteAllText("$dir\tls\ext", 'subjectAltName=DNS:github.com,DNS:api.github.com')
  & $openssl x509 -req -in srv.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 3 -extfile ext -out srv.pem 2>&1 | Out-File "$dir\openssl.log" -Append
  Pop-Location
  if (-not (Test-Path "$dir\tls\srv.pem")) { "no certificate, with $openssl"; Get-Content "$dir\openssl.log"; exit 1 }
  $ca = Import-Certificate "$dir\tls\ca.pem" -CertStoreLocation Cert:\LocalMachine\Root
  Add-Content $hosts "`r`n127.0.0.1 github.com`r`n127.0.0.1 api.github.com"; ipconfig /flushdns | Out-Null
  $web = Start-Process $Python -ArgumentList "`"$PSScriptRoot\practice_github.py`" `"$dir\releases`" 443 `"$dir\tls\srv.pem`" `"$dir\tls\srv.key`"" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$dir\github.log" -RedirectStandardError "$dir\github.err"
  $env:APP = '"' + $exe.Replace('\', '/') + '"'; $env:APP_CONF = $conf; $env:APP_FILES = "$dir\files"; $env:PRACTICE = $dir; $env:PYTHONUTF8 = '1'; $env:PYTHONUNBUFFERED = '1'; $env:APP_SET = '{"update_branch": "nightly", "update_by_itself": "true"}'; $env:PRINTER = 'Bambu Lab H2C 0.4 nozzle'
  if ($Shelf) { New-Item -ItemType Junction -Path "$dir\shelf" -Target $Shelf | Out-Null }
  & $Python "$PSScriptRoot\fresh.py"; $code = $LASTEXITCODE
  if ($Steps -and -not $code) { $do, $rest = $Steps.Split(','); if ($do -eq 'settings') { & $Python "$PSScriptRoot\settings_app.py" @($rest | ? { $_ }) } else { & $Python "$PSScriptRoot\update_app.py" $Steps.Split(',') }; $code = $LASTEXITCODE; "Windows lists $((Listed).DisplayVersion)" }
} finally {
  Get-Process | ? { $_.Path -and $root -and $_.Path.StartsWith($root) } | Stop-Process -Force
  if ($web) { Stop-Process -Id $web.Id -Force -EA 0 }
  [IO.File]::WriteAllText($hosts, $was); ipconfig /flushdns | Out-Null
  if ($ca) { Remove-Item "Cert:\LocalMachine\Root\$($ca.Thumbprint)" -EA 0 }
  Get-Content "$dir\github.log" -Tail 5 -EA 0; "logs: $dir and $conf\log"
}
exit $code
