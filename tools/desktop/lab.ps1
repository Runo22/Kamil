# Tries Kamil on a real Windows desktop (see desktop_lab.cpp). What it finds goes to .\out, first summary.txt; it never fails
# the job. parts.txt says which parts run: windows (without Kamil), focus, win-d, usb, front, system, memory,
# start, early, race, dialog (and ways), lan, inside.
$ErrorActionPreference = 'Continue'
$out = Join-Path (Get-Location) 'out'; New-Item -ItemType Directory -Force $out | Out-Null
$lab = (Get-ChildItem -Recurse -Filter desktop_lab.exe | Select-Object -First 1).FullName
$new = (Get-ChildItem lab -Recurse -Filter Kamil.exe | Select-Object -First 1).FullName
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Say($t) { $t | Tee-Object -FilePath "$out\summary.txt" -Append }
function Shot($name) {
  $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds; $i = New-Object Drawing.Bitmap $b.Width, $b.Height
  [Drawing.Graphics]::FromImage($i).CopyFromScreen(0, 0, 0, 0, $i.Size); $i.Save("$out\$name.png")
}
$os = Get-CimInstance Win32_OperatingSystem
$ubr = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').UBR
Say "== $($os.Caption) $($os.Version).$ubr, explorer: $((Get-Process explorer -ErrorAction SilentlyContinue | Measure-Object).Count)"
Get-Process ServerManager -ErrorAction SilentlyContinue | Stop-Process -Force
if ($os.Caption -match 'Windows 11') {  # the pages of the first sign-in cover everything
  New-Item 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\OOBE' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\OOBE' DisablePrivacyExperience 1 -Type DWord
  Say "first sign-in: $((Get-Process | Where-Object { $_.Name -match 'WWAHost|OOBE|CloudExperience' }).Name -join ', ')"
  Get-Process | Where-Object { $_.Name -match 'WWAHost|OOBE|CloudExperience' } | Stop-Process -Force -ErrorAction SilentlyContinue
  Start-Sleep 2; Shot 'first-sign-in-1'
  Get-Process explorer | Stop-Process -Force; Start-Sleep 9
  if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe; Start-Sleep 6 }
  foreach ($i in 1..3) { [Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep 1 }  # the Start menu opens by itself the first time
  Get-Process SearchHost, StartMenuExperienceHost -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 3  # one of them may keep the keyboard for good
  Shot 'first-sign-in-2'
}
$parts = (Get-Content (Join-Path $PSScriptRoot 'parts.txt')) -split '\s+' | Where-Object { $_ }
Say "parts: $parts"

if ('windows' -in $parts) {
Say '== windows alone, animations and many programs'
& $lab "$out\windows" -many 2>&1 | Out-Null
Select-String -Path "$out\windows\log.txt" -Pattern 'Windows 10|seen:' | ForEach-Object { Say $_.Line.Substring(0, [Math]::Min(170, $_.Line.Length)) }

}

# ---- Kamil, portable, with a few notes
$dir = 'C:\KamilLab'; New-Item -ItemType Directory -Force "$dir\data" | Out-Null
$base = "general:`n  language: tr`n  hotkey: Ctrl+Alt+K`n  hide_on_focus_loss: false`nsearch:`n  user_folder: false`n"
$notes = "# Yapılacak`r`n- [ ] ! Bir`r`n- [ ] Iki`r`n- [ ] Uc`r`n"
function Say-Widget($folder) {  # top: over the desktop that Win+D shows; uncovered: how much of it can be seen
  Select-String -Path "$folder\log.txt" -Pattern 'seen:' | ForEach-Object { if ($_.Line -match '^\s*(\d+)\s+(.*?)\s+seen:.*Kamil\.NotesWidget (.*)$') { Say ("{0,6} {1,-28} {2}" -f $Matches[1], $Matches[2], $Matches[3]) } }
  Select-String -Path "$folder\log.txt" -Pattern 'launcher (above|by|after)' | ForEach-Object { Say "       $($_.Line)" }
}
function Start-Kamil($exe, $settings, $withNotes) {
  Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 600
  Copy-Item $exe "$dir\Kamil.exe" -Force; New-Item -ItemType Directory -Force "$dir\data" | Out-Null
  Remove-Item "$dir\data\*" -Recurse -Force -ErrorAction SilentlyContinue
  Set-Content "$dir\data\settings.yaml" $settings -Encoding utf8 -NoNewline
  if ($withNotes) { Set-Content "$dir\data\notes.md" $notes -Encoding utf8 -NoNewline }
  Start-Process "$dir\Kamil.exe" -ArgumentList '--autostart'
  Start-Sleep 5
}
foreach ($how in '-focus', '-many', '-wallpaper') {  # the last one stays until Explorer starts again
  if ($(if ($how -eq '-focus') { 'focus' } else { 'win-d' }) -notin $parts) { continue }
  $name = "kamil$how"
  Start-Kamil $new $base $true
  & $lab "$out\$name" 'Kamil.NotesWidget' $how 2>&1 | Out-Null
  Copy-Item "$dir\data\cache\kamil.log" "$out\$name\kamil.log" -ErrorAction SilentlyContinue
  Say "== $name"; Say-Widget "$out\$name"
}

# ---- "Safely remove USB drive" (see usb_lab.cpp); this folder is on that disk, so it always is in use
if ('usb' -in $parts) {
  Say '== removing a drive'
  Get-Volume | Where-Object DriveLetter | ForEach-Object { Say "$($_.DriveLetter): $($_.FileSystemLabel) $([int]($_.Size / 1GB)) GB" }
  Copy-Item (Get-ChildItem lab -Recurse -Filter usb_lab.exe | Select-Object -First 1).FullName C:\usb_lab.exe
  if (Test-Path 'D:\') {
    $hold = Start-Process powershell -ArgumentList '-NoProfile', '-Command', "`$f = [IO.File]::Open('D:\open.txt', 'OpenOrCreate'); Start-Sleep 60" -PassThru -WindowStyle Hidden -WorkingDirectory C:\
    Start-Sleep 3
  }
  Say ((& C:\usb_lab.exe eject 'D:') -join "`n")
  if ($hold) { Stop-Process $hold -Force -ErrorAction SilentlyContinue }
  # Kamil itself, for which that disk is a stick: its row, its folder, and the card when it is in use
  Start-Kamil (Get-ChildItem lab -Recurse -Filter KamilUsb.exe | Select-Object -First 1).FullName $base $false
  function Keys($k, $wait) { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds $wait }
  Keys '^%k' 900; Keys 'usb' 900; Shot 'usb-list'; Keys '{ESC}' 400; Keys '{ESC}' 400
  Keys '^%k' 900; Keys 'usb' 900; Keys '{DOWN}' 400; Shot 'usb-row'; Keys '{ENTER}' 3500; Shot 'usb-folder'
  Say "folders open in Explorer: $((New-Object -ComObject Shell.Application).Windows() | ForEach-Object { $_.LocationURL })"
  Keys '^%k' 900; Keys 'usb' 900; Keys '{ENTER}' 4000; Shot 'usb-card'
  Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
  $toast = New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ClassNameProperty), 'Kamil.Toast'
  Say "cards: $(([Windows.Automation.AutomationElement]::RootElement.FindAll('Children', $toast) | ForEach-Object { $_.Current.Name }) -join ' | ')"
  Get-Content "$dir\data\cache\kamil.log" -ErrorAction SilentlyContinue | Select-String '\[usb\]' | ForEach-Object { Say "       $($_.Line)" }
}

# ---- does Kamil get the keyboard while something of Windows is in front?
if ('front' -in $parts) {
  Say '== in front of the Start menu and the search'
  function Open-Of-Windows($state) {
    if ($state -in 'start', 'search') { [Windows.Forms.SendKeys]::SendWait('^{ESC}'); Start-Sleep -Milliseconds 1300 }
    if ($state -eq 'search') { [Windows.Forms.SendKeys]::SendWait('calc'); Start-Sleep -Milliseconds 1000 }
    if ($state -eq 'notifications') { Start-Process 'ms-actioncenter:'; Start-Sleep -Milliseconds 1800 }
  }
  Start-Kamil $new $base $false
  foreach ($state in 'nothing', 'start', 'search', 'notifications', 'notepad') {
    if ($state -eq 'notepad') { Start-Process notepad; Start-Sleep 3 }
    Open-Of-Windows $state; Shot "front-$state-before"
    [Windows.Forms.SendKeys]::SendWait('^%k'); Start-Sleep -Milliseconds 1200; [Windows.Forms.SendKeys]::SendWait('ip'); Start-Sleep 1; Shot "front-$state"
    foreach ($i in 1..3) { [Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep -Milliseconds 300 }
  }
  # a window that is open already, from the list of programs
  Add-Type -Name Front -Namespace Lab -MemberDefinition '[DllImport("user32.dll")] public static extern System.IntPtr GetForegroundWindow(); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(System.IntPtr w, out uint pid);'
  function In-Front { $p = 0; [Lab.Front]::GetWindowThreadProcessId([Lab.Front]::GetForegroundWindow(), [ref]$p) | Out-Null; (Get-Process -Id $p -ErrorAction SilentlyContinue).Name }
  Start-Process charmap; Start-Sleep 3; $was = In-Front
  [Windows.Forms.SendKeys]::SendWait('^%k'); Start-Sleep 1; [Windows.Forms.SendKeys]::SendWait('kill notepad'); Start-Sleep 2; $own = In-Front
  [Windows.Forms.SendKeys]::SendWait('^k'); Start-Sleep 1; [Windows.Forms.SendKeys]::SendWait('getir'); Start-Sleep 1; Shot 'front-bring'
  [Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep 2; Shot 'front-brought'; Say "in front: $was, then $own, then $(In-Front)"
  Get-Process notepad, charmap -ErrorAction SilentlyContinue | Stop-Process -Force
  Get-Content "$dir\data\cache\kamil.log" -ErrorAction SilentlyContinue | Select-String '\[ui\]' | ForEach-Object { Say "       $($_.Line)" }
}

# ---- what Kamil asks Windows about this computer, and what it changes (system_lab.cpp)
if ('system' -in $parts) {
  Say '== system'
  $sys = (Get-ChildItem lab -Recurse -Filter system_lab.exe | Select-Object -First 1).FullName
  function Ask { Say "-- $args"; Say ((& $sys @args 2>&1) -join "`n") }
  Ask net; Ask path; Ask follow; Ask pc; Ask devices; Ask ports; Ask ps
  Start-Process notepad; $hold = Start-Process powershell -ArgumentList '-NoProfile', '-Command', "`$f = [IO.File]::Open('C:\held file.txt', 'OpenOrCreate'); Start-Sleep 90" -PassThru -WindowStyle Hidden -WorkingDirectory C:\
  Copy-Item C:\Windows\System32\ping.exe C:\held.exe; Start-Process C:\held.exe -ArgumentList '-n 90 127.0.0.1' -WindowStyle Hidden; Start-Sleep 4
  Ask who 'C:\held file.txt'; Ask who C:\held.exe; Ask who C:\Windows\notepad.exe
  Ask end 'held file'; Ask end held.exe; Ask end notepad; Start-Sleep 1; Ask ps held; Ask ps notepad
  $nic = Get-NetAdapter -IncludeHidden:$false | Where-Object { $_.Name -match 'nat|Default Switch|Loopback' } | Select-Object -First 1
  if (-not $nic) { try { New-VMSwitch -Name KamilLab -SwitchType Internal -ErrorAction Stop | Out-Null; Start-Sleep 5; $nic = Get-NetAdapter -Name '*KamilLab*' } catch { Say "no adapter to try it on: $_" } }
  if ($nic) { Ask set $nic.Name '10.9.8.7/16 10.9.0.1'; Ask set $nic.Name '10.9.8.7'; Ask set $nic.Name '=10.9.8.7/24,10.9.9.7/24 gw=10.9.8.1 dns=10.9.8.1,10.9.8.2'; Ask set $nic.Name '=10.9.8.7/24 dns=10.9.8.1' '=auto' '=auto dns=10.9.8.1' }

  # entries of the Start menu that are not the program they start: their names are not taken for "kill"
  foreach ($a in (New-Object -ComObject Shell.Application).NameSpace('shell:AppsFolder').Items()) {
    $t = $a.ExtendedProperty('System.Link.TargetParsingPath')
    if ($t -match '\\(explorer|cmd|pythonw|powershell|mmc)\.exe$') { Say "  app: $($a.Name) | $t | $($a.ExtendedProperty('System.Link.Arguments'))" }
  }

  # Kamil itself: the lists, and what each of them does
  Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
  $root = [Windows.Automation.AutomationElement]::RootElement; $class = [Windows.Automation.AutomationElement]::ClassNameProperty
  function Cards { ($root.FindAll('Children', (New-Object Windows.Automation.PropertyCondition $class, 'Kamil.Toast')) | ForEach-Object { $_.Current.Name }) -join ' | ' }
  function Windows-Open { ($root.FindAll('Children', [Windows.Automation.Condition]::TrueCondition) | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) -join ' | ' }
  function Keys($k, $wait) { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds $wait }
  function Type-In($text, $wait = 900) { Keys '^%k' 700; Keys $text $wait }
  function Leave { Keys '{ESC}' 250; Keys '{ESC}' 250; Keys '{ESC}' 300 }
  Start-Kamil $new $base $false
  foreach ($q in 'ip', 'path', 'pc', 'com', 'kill', 'kill notepad', 'ortam') { if ($q -eq 'kill notepad') { Start-Process notepad; Start-Sleep 3 }; Type-In $q 1300; Shot "sys-$($q -replace ' ', '-')"; Leave }
  Type-In 'aygit' 2500; Shot 'sys-aygit'; Leave
  Type-In 'kill notepad'; Keys '{ENTER}' 2500; Say "kill notepad: left $((Get-Process notepad -ErrorAction SilentlyContinue | Measure-Object).Count), cards: $(Cards)"; Shot 'sys-killed'
  if ($nic) {
    Type-In 'vethernet'; Keys '{ENTER}' 500; Keys '10.9.8.7' 600; Shot 'sys-ip-list'; Keys '{ENTER}' 7000
    Say "address: $((Get-NetIPAddress -InterfaceIndex $nic.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue).IPAddress -join ', '), cards: $(Cards)"; Shot 'sys-ip-card'
    Type-In 'vethernet'; Keys '{ENTER}' 500; Shot 'sys-ip-back'; Leave
  }
  Type-In 'C:\Windows\Web\' 1200; Keys '^k' 500; Keys 'path' 500; Shot 'sys-path-add'; Keys '{ENTER}' 2500
  Say "PATH of the user ends with: $(((Get-ItemProperty HKCU:\Environment).Path -split ';')[-1]), cards: $(Cards)"
  Type-In 'path'; Keys '{ENTER}' 3000; Shot 'sys-env'; Say "windows: $(Windows-Open)"; Get-Process rundll32 -ErrorAction SilentlyContinue | Stop-Process -Force
  Type-In 'aygit' 2500; Keys '{ENTER}' 4000; Shot 'sys-device'; Say "windows: $(Windows-Open)"; Get-Process rundll32 -ErrorAction SilentlyContinue | Stop-Process -Force
  Start-Process explorer.exe 'C:\Windows\Web'; Start-Sleep 4  # its window belongs to a process of its own
  $before = (Get-Process explorer -ErrorAction SilentlyContinue).Id -join ','
  Type-In 'kill explorer'; Shot 'sys-shell'; Keys '{ENTER}' 9000; Say "explorer: $before -> $((Get-Process explorer -ErrorAction SilentlyContinue).Id -join ','), cards: $(Cards)"; Shot 'sys-shell-back'
  Get-Content "$dir\data\cache\kamil.log" -ErrorAction SilentlyContinue | Select-String '\[(net|kill|path|env|ui)\]' | ForEach-Object { Say "       $($_.Line)" }
  Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force
}

function Mem($label) {
  $p = Get-Process Kamil -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $p) { Say "$label : Kamil is not running"; return }
  $w = (Get-Counter '\Process(Kamil*)\Working Set - Private' -ErrorAction SilentlyContinue).CounterSamples | Select-Object -First 1
  Say ("{0,-40} private working set {1,6:N1} MB   working set {2,6:N1}   private bytes {3,6:N1}   threads {4}" -f $label, ($w.CookedValue / 1MB), ($p.WorkingSet64 / 1MB), ($p.PrivateMemorySize64 / 1MB), $p.Threads.Count)
}
function Keys($k, $wait) { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds $wait }
function Log-Lines($pattern) { Get-Content "$dir\data\cache\kamil.log" -Encoding utf8 -ErrorAction SilentlyContinue | Select-String $pattern | ForEach-Object { Say "       $($_.Line)" } }

# ---- the windows in which programs ask for a file (dialog_lab.cpp)
if ('dialog' -in $parts -or 'ways' -in $parts) {
  Say '== windows for opening and saving'
  $dlg = (Get-ChildItem lab -Recurse -Filter dialog_lab.exe | Select-Object -First 1).FullName
  New-Item -ItemType Directory -Force 'C:\Lab\proje\src', 'C:\Lab\baska klasor' | Out-Null
  Set-Content 'C:\Lab\proje\rapor.txt', 'C:\Lab\baska klasor\not.txt' 'x'
  function Dlg { Say "-- $args"; Say ((& $dlg @args 2>&1) -join "`n") }
  function Show-Dialog($kind, $name, $from = 'C:\Lab\proje') {
    Remove-Item C:\Lab\result.txt -ErrorAction SilentlyContinue
    Start-Process $dlg -ArgumentList 'show', $kind, "`"$from`"", "`"$name`"", 'C:\Lab\result.txt'; Start-Sleep 3
  }
  function Result($how) { Keys $how 1200; Say "   result: $(Get-Content C:\Lab\result.txt -Encoding utf8 -ErrorAction SilentlyContinue)"; Get-Process dialog_lab -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 400 }
  if ('ways' -in $parts) {  # which way does it go, and what comes of the name?
    foreach ($kind in 'save', 'open', 'folder') {
      foreach ($way in 'hidden', 'click', 'keys', 'replace', 'notify') {
        if ($kind -ne 'save' -and $way -in 'replace', 'notify') { continue }
        Say "---- $kind, $way"
        Show-Dialog $kind $(if ($kind -eq 'save') { "yeni-$way.txt" } else { '' }); Dlg try $way 'C:\Lab\baska klasor'; Shot "way-$kind-$way"; Result '{ENTER}'; Keys '{ESC}' 300
      }
    }
  }
  if ('dialog' -in $parts) {
  Show-Dialog save 'rapor.txt'; Shot 'dialog-save'; Dlg tree; Result '{ESC}'
  foreach ($kind in 'open', 'save', 'folder', 'old') {
    Say "---- $kind"
    Show-Dialog $kind $(if ($kind -in 'save', 'old') { "yeni-$kind.txt" } else { '' }); Dlg go 'C:\Lab\baska klasor'; Shot "dialog-$kind-gone"; Result '{ENTER}'
  }
  Say '---- from a folder with a long path, to one with a long path'
  $deep = 'C:\Lab\proje\cok uzun bir klasor adi buraya yazilir\ikinci uzun klasor adi da burada\ucuncu uzun klasor adi'; New-Item -ItemType Directory -Force $deep | Out-Null
  Show-Dialog save 'yeni-derin.txt' $deep; Shot 'dialog-deep'; Dlg go 'C:\Lab\baska klasor'; Dlg go $deep; Shot 'dialog-deep-gone'; Result '{ENTER}'
  Show-Dialog folder ''; Dlg look 'C:\Lab\baska klasor'; Result '{ESC}'
  Show-Dialog open ''; Dlg file 'C:\Lab\baska klasor\not.txt'; Result '{ESC}'
  Say "not where it was: $((Get-ChildItem C:\Lab\proje -Filter yeni*).Name -join ', ')"
  Start-Process explorer.exe 'C:\Lab\proje\src'; Start-Sleep 3; Start-Process explorer.exe '"C:\Lab\baska klasor"'; Start-Sleep 4; Dlg explorer
  # Kamil itself over them: the first row is the folder that is open in Explorer
  Start-Kamil $new ($base + "dev:`n  project_roots: ['C:\Lab']`n") $false
  foreach ($kind in 'open', 'save', 'folder', 'old') {
    Say "---- Kamil over $kind"
    Show-Dialog $kind $(if ($kind -in 'save', 'old') { 'rapor.txt' } else { '' }); Keys '^%k' 1300; Shot "dialog-$kind-kamil"; Keys '{ENTER}' 2000; Shot "dialog-$kind-kamil-2"; Dlg where; Result '{ENTER}'
  }
  New-Item -ItemType Directory -Force 'C:\Lab\kart' | Out-Null; git init -q C:\Lab\kart; Set-Content 'C:\Lab\kart\ayarlar.txt' 'x'; Start-Sleep 1
  Start-Kamil $new ($base + "dev:`n  project_roots: ['C:\Lab']`n") $false; Start-Sleep 3
  Say '---- a project, by its name'; Show-Dialog save 'rapor.txt'; Keys '^%k' 900; Keys 'kart' 1200; Shot 'dialog-typed'; Keys '{ENTER}' 2000; Dlg where; Result '{ENTER}'
  foreach ($kind in 'open', 'save', 'folder') { Say "---- a file, over $kind"; Show-Dialog $kind $(if ($kind -eq 'save') { 'rapor.txt' } else { '' }); Keys '^%k' 900; Keys 'ayarlar.txt' 1200; Shot "dialog-file-$kind"; Keys '{ENTER}' 2000; Dlg where; Result '{ENTER}' }
  Say '---- only go there, by the list of actions'; Show-Dialog folder ''; Keys '^%k' 1300; Keys '^k' 600; Shot 'dialog-actions'; Keys '{DOWN}' 200; Keys '{ENTER}' 1800; Dlg where; Result '{ESC}'
  # a real program: what is written in Notepad is saved where Kamil says
  Start-Process notepad; Start-Sleep 4; Keys 'merhaba' 400; Keys '^s' 3000; Shot 'dialog-notepad'; Dlg where; Keys 'notum.txt' 500; Keys '^%k' 1300; Keys '{ENTER}' 2000; Shot 'dialog-notepad-2'; Dlg where; Keys '{ENTER}' 1500
  Say "saved by Notepad: $((Get-ChildItem C:\Lab -Recurse -Filter notum*).FullName -join ', ')"
  Log-Lines '\[(dialog|ui)\]'; Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force
  Get-Process notepad -ErrorAction SilentlyContinue | Stop-Process -Force
  }
}

# ---- who is in the network: the computer's own, and one that is made for it (system_lab.cpp)
if ('lan' -in $parts) {
  Say '== who is in the network'
  $sys = (Get-ChildItem lab -Recurse -Filter system_lab.exe | Select-Object -First 1).FullName
  function Ask { Say "-- $args"; Say ((& $sys @args 2>&1) -join "`n") }
  Ask net; Ask lan Ethernet
  $image = if ($os.Caption -match '2022') { 'mcr.microsoft.com/windows/nanoserver:ltsc2022' } elseif ($os.Caption -match '2025') { 'mcr.microsoft.com/windows/nanoserver:ltsc2025' }
  if ($image -and (Get-Command docker -ErrorAction SilentlyContinue)) {
    Say "docker: $(docker pull -q $image 2>&1)"
    docker network create -d nat --subnet 192.168.77.0/24 -o com.docker.network.windowsshim.networkname=lab24 lab24 | Out-Null; Start-Sleep 3; Ask net
    docker run -d --name kart1 --network lab24 $image ping -t 127.0.0.1 | Out-Null; Start-Sleep 5
    Say "kart1: $(docker inspect -f '{{range .NetworkSettings.Networks}}{{.IPAddress}} {{.MacAddress}}{{end}}' kart1)"
    Ask lan lab24; docker stop -t 1 kart1 | Out-Null; Say 'kart1 is stopped'; Ask lan lab24; docker start kart1 | Out-Null; Start-Sleep 5
    # Kamil itself, for that network: a second one comes while the list is open, and goes
    Start-Kamil $new $base $false
    Keys '^%k' 900; Keys 'vethernet lab24' 900; Keys '{ENTER}' 600; Keys 'bilgisayar' 500; Shot 'lan-adapter'; Keys '{ENTER}' 4500; Shot 'lan-list'
    docker run -d --name kart2 --network lab24 $image ping -t 127.0.0.1 | Out-Null; Start-Sleep 9; Shot 'lan-new'
    docker stop -t 1 kart2 | Out-Null; Start-Sleep 9; Shot 'lan-gone'; Keys '{ESC}' 300; Keys '{ESC}' 300; Keys '{ESC}' 300
    Keys '^%k' 900; Keys 'ip tara' 5000; Shot 'lan-hardware'; Keys '{ESC}' 300; Keys '{ESC}' 300
    Log-Lines '\[(lan|net)\]'
  }
}

# ---- a text in the files of a large project, with everything Windows does when files are read
if ('inside' -in $parts) {
  Say '== search inside files'
  $vcpkg = @('C:\vcpkg', 'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Tools') | Where-Object { Test-Path $_ } | Select-Object -First 1
  Say "$vcpkg, Defender: $((Get-MpComputerStatus -ErrorAction SilentlyContinue).RealTimeProtectionEnabled)"
  $project = "general:`n  language: tr`n  hotkey: Ctrl+Alt+K`n  hide_on_focus_loss: false`nsearch:`n  user_folder: false`ndev:`n  project_roots: ['$vcpkg']`n"
  Start-Kamil $new $project $false; for ($i = 0; $i -lt 30 -and -not (Select-String "$dir\data\cache\kamil.log" -Pattern '\[files\] scan' -Quiet); $i++) { Start-Sleep 1 }
  Start-Sleep 4; Mem 'before'; Keys '^%k' 900; Keys 'vcpkg' 900; Keys '{ESC}' 300; Keys '{ESC}' 300; Start-Sleep 3; Mem 'a search by name'
  Keys '^%k' 900; Keys 'bul vcpkg{_}cmake{_}configure' 1500; Shot 'inside-1'; Start-Sleep 12; Shot 'inside-2'
  Keys '{ESC}' 300; Keys '{ESC}' 300; Start-Sleep 3; Mem 'one search inside files'; Keys '^%k' 900; Keys 'bul vcpkg{_}from{_}github' 5000; Shot 'inside-3'
  Keys '%x' 900; Shot 'inside-4'; Keys '{ENTER}' 900; Shot 'inside-5'; Keys '{ESC}' 500; Keys '^i' 1200; Shot 'inside-6'; Keys '^i' 400; Keys '{ESC}' 300; Keys '{ESC}' 300; Start-Sleep 3; Mem 'the list and the preview as well'
  Keys '^%k' 900; Keys 'bul zlib' 5000; Shot 'inside-7'; Keys '{ESC}' 300; Keys '{ESC}' 300; Start-Sleep 2; Mem 'after searching inside files'
  Get-Content "$dir\data\settings.yaml" -Encoding utf8 | Select-String 'ignore' -Context 0, 2 | ForEach-Object { Say "       $_" }
  Log-Lines '\[(inside|files)\]'
  Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force
}

function Use-Launcher {
  [Windows.Forms.SendKeys]::SendWait('^%k'); Start-Sleep 1
  foreach ($k in 'n', 'o', 't', 'e', 'p') { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 150 }
  Start-Sleep 1; Shot 'launcher'; [Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep 2
}
if ('memory' -in $parts) {
Say '== memory'
Start-Kamil $new $base $false; Mem 'no notes'
Start-Kamil $new $base $true; Mem 'notes, widget'; Use-Launcher; Mem 'notes, widget, launcher used'; Start-Sleep 12; Mem 'the same, 12 s later'
$many = "general:`n  language: tr`n  hotkey: Ctrl+Alt+K`nsearch:`n  user_folder: true`n  folders:`n    - path: 'C:\hostedtoolcache'`n    - path: 'C:\Program Files'`n"
Start-Kamil $new $many $true; for ($i = 0; $i -lt 40 -and -not (Select-String "$dir\data\cache\kamil.log" -Pattern '\[files\] scan:' -Quiet); $i++) { Start-Sleep 1 }
Start-Sleep 3; Mem 'many files'; Start-Sleep 8; Mem 'many files, when the index is saved'
Get-Content "$dir\data\cache\kamil.log" | Select-String 'files\] scan' | ForEach-Object { Say "       $($_.Line)" }
[Windows.Forms.SendKeys]::SendWait('^%k'); Start-Sleep 1
[Windows.Forms.SendKeys]::SendWait('kamil diagnostics'); Start-Sleep 1; Shot 'diagnostics'; [Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep 3
Get-Content "$dir\data\cache\diagnostics.txt" -Encoding utf8 -ErrorAction SilentlyContinue | Select-String 'Memory|file index|graphics' | ForEach-Object { Say "       $($_.Line)" }
Get-Process notepad -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force
}

# ---- starting with Windows: what Kamil sets up itself (not portable)
if ('start' -in $parts) {
Say '== start with Windows'
$app = "$env:APPDATA\Kamil"; New-Item -ItemType Directory -Force $app, 'C:\KamilRun & co' | Out-Null; Copy-Item $new 'C:\KamilRun & co\Kamil.exe' -Force
Set-Content "$app\settings.yaml" "general:`n  start_with_windows: true`n" -Encoding utf8 -NoNewline
$task = "Kamil ($env:USERNAME)"
Start-Process 'C:\KamilRun & co\Kamil.exe' -ArgumentList '--autostart'; Start-Sleep 5
Say "on:  $((schtasks /query /tn $task /xml 2>&1 | Out-String) -replace '\s+', ' ')"
Say "Run key: $((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run').Kamil)"
Set-Content "$app\settings.yaml" "general:`n  start_with_windows: false`n" -Encoding utf8 -NoNewline; Start-Sleep 4
Say "off: $((schtasks /query /tn $task 2>&1 | Out-String) -replace '\s+', ' ')"
Get-Content "$env:LOCALAPPDATA\Kamil\cache\kamil.log" -ErrorAction SilentlyContinue | Select-String 'autostart' | ForEach-Object { Say "       $($_.Line)" }
Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force

}

# ---- Kamil may be there before the taskbar and the desktop are
if ('early' -in $parts) {
  Say '== started before the desktop is there'
  reg add 'HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon' /v AutoRestartShell /t REG_DWORD /d 0 /f | Out-Null
  Get-Process explorer -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 2
  Start-Kamil $new $base $true
  Say "explorer: $((Get-Process explorer -ErrorAction SilentlyContinue | Measure-Object).Count), Kamil: $((Get-Process Kamil -ErrorAction SilentlyContinue | Measure-Object).Count)"
  Shot 'early-1'; Start-Process explorer.exe; Start-Sleep 10; Shot 'early-2'
  & $lab "$out\early" 'Kamil.NotesWidget' -focus 2>&1 | Out-Null
  Say-Widget "$out\early"
  Get-Content "$dir\data\cache\kamil.log" -ErrorAction SilentlyContinue | Select-String 'tray|widget' | Select-Object -First 6 | ForEach-Object { Say "       $($_.Line)" }
}

# ---- a user without administrator rights makes the same task; then who is first at sign-in, the task or the Run key?
if ('race' -in $parts) { try {
  Say '== a standard user, and the race at sign-in'
  $pw = 'Lab!' + [guid]::NewGuid().ToString('N').Substring(0, 12)
  net user labuser $pw /add /y | Out-Null; net localgroup 'Remote Desktop Users' labuser /add | Out-Null
  icacls $dir /grant 'Users:(OI)(CI)M' /q | Out-Null
  $sid = (New-Object Security.Principal.NTAccount('labuser')).Translate([Security.Principal.SecurityIdentifier]).Value
  Copy-Item $lab "$dir\lab.exe"; Set-Content "$dir\stamp.cmd" "@echo %1 %time%>>$dir\race.txt`r`n@$dir\lab.exe $dir -who %1" -Encoding ascii
  $xml = "<?xml version=`"1.0`" encoding=`"UTF-16`"?><Task version=`"1.2`" xmlns=`"http://schemas.microsoft.com/windows/2004/02/mit/task`"><Triggers><LogonTrigger><UserId>$sid</UserId></LogonTrigger></Triggers><Principals><Principal id=`"Author`"><UserId>$sid</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals><Settings><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><Priority>4</Priority></Settings><Actions Context=`"Author`"><Exec><Command>$dir\stamp.cmd</Command><Arguments>task</Arguments></Exec></Actions></Task>"
  [IO.File]::WriteAllText("$dir\race.xml", $xml, [Text.Encoding]::Unicode)
  Set-Content "$dir\make.cmd" "@whoami /groups | findstr /i `"Label Admin`" > $dir\who.txt`r`n@schtasks /create /tn KamilRace /xml $dir\race.xml /f > $dir\make.txt 2>&1" -Encoding ascii
  $cred = New-Object Management.Automation.PSCredential ".\labuser", (ConvertTo-SecureString $pw -AsPlainText -Force)
  Start-Process cmd -ArgumentList "/c $dir\make.cmd" -Credential $cred -WorkingDirectory $dir -LoadUserProfile -Wait
  Say "standard user: $((Get-Content "$dir\who.txt" -ErrorAction SilentlyContinue) -join ' | ' -replace '\s+', ' ') -> $((Get-Content "$dir\make.txt" -ErrorAction SilentlyContinue) -join ' ')"
  foreach ($n in 1..3) { reg add HKLM\Software\Microsoft\Windows\CurrentVersion\Run /v "Lab$n" /d "$dir\stamp.cmd run$n" /f | Out-Null }
  Set-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
  Set-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp' UserAuthentication 0
  Enable-NetFirewallRule -DisplayGroup 'Remote Desktop' -ErrorAction SilentlyContinue; Start-Service TermService -ErrorAction SilentlyContinue
  reg add 'HKCU\Software\Microsoft\Terminal Server Client' /v AuthenticationLevelOverride /t REG_DWORD /d 0 /f | Out-Null
  cmdkey /generic:TERMSRV/127.0.0.2 /user:labuser /pass:$pw | Out-Null
  foreach ($round in 1, 2) {
    Remove-Item "$dir\race.txt" -ErrorAction SilentlyContinue
    $t0 = Get-Date; Start-Process mstsc -ArgumentList '/v:127.0.0.2', '/w:800', '/h:600'
    for ($i = 0; $i -lt 70 -and (Get-Content "$dir\race.txt" -ErrorAction SilentlyContinue | Measure-Object).Count -lt 4; $i++) { Start-Sleep 1 }
    $e = Get-Process explorer -IncludeUserName -ErrorAction SilentlyContinue | Where-Object { $_.UserName -match 'labuser' } | Select-Object -First 1
    Say "round $round, connected at $($t0.ToString('HH:mm:ss')), explorer of labuser started at $(if ($e) { $e.StartTime.ToString('HH:mm:ss.ff') } else { '-' }): $((Get-Content "$dir\race.txt" -ErrorAction SilentlyContinue) -join ', ')"
    Shot "race-$round"
    $s = (query session labuser 2>$null | Select-String 'labuser' | ForEach-Object { ($_.Line -split '\s+' | Where-Object { $_ -match '^\d+$' } | Select-Object -First 1) })
    if ($s) { logoff $s; Start-Sleep 8 }
    Get-Process mstsc -ErrorAction SilentlyContinue | Stop-Process -Force
  }
  foreach ($n in 'task', 'run1') { Say "$n : $((Get-Content "$dir\who-$n.txt" -Encoding utf8 -ErrorAction SilentlyContinue | Select-Object -First 2) -join ', ')" }
  $a = Get-Content "$dir\who-task.txt" -Encoding utf8; $b = Get-Content "$dir\who-run1.txt" -Encoding utf8
  Compare-Object $a $b | ForEach-Object { Say "  only $(if ($_.SideIndicator -eq '<=') { 'the task' } else { 'the Run key' }): $($_.InputObject)" }
} catch { Say "race: $_" } }
exit 0
