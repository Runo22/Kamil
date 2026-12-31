# Looks at a real Windows desktop (see desktop_lab.cpp). Everything it finds goes to .\out; it never fails the job.
$ErrorActionPreference = 'Continue'
$out = Join-Path (Get-Location) 'out'; New-Item -ItemType Directory -Force $out | Out-Null
$lab = (Get-ChildItem -Recurse -Filter desktop_lab.exe | Select-Object -First 1).FullName
$kamil = (Get-ChildItem -Recurse -Filter Kamil.exe | Select-Object -First 1).FullName
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class U {
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
}
'@
function Say($t) { $t | Tee-Object -FilePath "$out\summary.txt" -Append }
Say "== $((Get-CimInstance Win32_OperatingSystem).Caption) $([Environment]::OSVersion.Version), session $([Diagnostics.Process]::GetCurrentProcess().SessionId), explorer: $((Get-Process explorer -ErrorAction SilentlyContinue | Measure-Object).Count), user $env:USERNAME"
Get-Process ServerManager -ErrorAction SilentlyContinue | Stop-Process -Force

Say '== windows alone'
& $lab "$out\windows" 2>&1 | Out-Null

# ---- Kamil, portable, with a few notes
$dir = 'C:\KamilLab'; New-Item -ItemType Directory -Force "$dir\data" | Out-Null; Copy-Item $kamil "$dir\Kamil.exe" -Force
$base = "general:`n  language: tr`n  hide_on_focus_loss: false`nsearch:`n  user_folder: false`n"
$notes = "# Yapılacak`r`n- [ ] ! Bir`r`n- [ ] Iki`r`n- [ ] Uc`r`n"
function Start-Kamil($settings, $withNotes) {
  Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 600
  Remove-Item "$dir\data\*" -Recurse -Force -ErrorAction SilentlyContinue
  Set-Content "$dir\data\settings.yaml" $settings -Encoding utf8 -NoNewline
  if ($withNotes) { Set-Content "$dir\data\notes.md" $notes -Encoding utf8 -NoNewline }
  Start-Process "$dir\Kamil.exe" -ArgumentList '--autostart'
  Start-Sleep 6
}
function Mem($label) {
  $p = Get-Process Kamil -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $p) { Say "$label : Kamil is not running"; return }
  $w = (Get-Counter '\Process(Kamil*)\Working Set - Private' -ErrorAction SilentlyContinue).CounterSamples | Select-Object -First 1
  Say ("{0,-46} private working set {1,6:N1} MB   working set {2,6:N1}   private bytes {3,6:N1}   threads {4}   gdi/user handles {5}" -f $label, ($w.CookedValue / 1MB), ($p.WorkingSet64 / 1MB), ($p.PrivateMemorySize64 / 1MB), $p.Threads.Count, $p.HandleCount)
}
function Use-Launcher {
  [void][U]::PostMessageW([U]::FindWindowW('Kamil.AppWindow', $null), 0x8001, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep 1
  foreach ($k in 'n', 'o', 't', 'e', 'p') { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 150 }
  Start-Sleep 1; [Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep 1
}
Say '== memory'
Start-Kamil $base $false; Mem 'no notes'; Use-Launcher; Mem 'no notes, launcher used'; Start-Sleep 12; Mem 'no notes, 12 s later'
Start-Kamil ($base + "notes:`n  widget: off`n") $true; Mem 'notes, widget off'; Use-Launcher; Start-Sleep 3; Mem 'notes, widget off, launcher used'
Start-Kamil $base $true; Mem 'notes, widget'; Use-Launcher; Start-Sleep 3; Mem 'notes, widget, launcher used'

Say '== Kamil and Win+D'
Start-Kamil $base $true
& $lab "$out\kamil" 'Kamil.NotesWidget' 2>&1 | Out-Null
Copy-Item "$dir\data\cache\kamil.log" "$out\kamil\kamil.log" -ErrorAction SilentlyContinue
Select-String -Path "$out\kamil\log.txt" -Pattern 'seen:' | ForEach-Object { Say ($_.Line -replace '.*?(\S.*?) seen:.*\| (Kamil\S+ .*)$', '$1 | $2') }
Say '-- kamil.log'; Get-Content "$out\kamil\kamil.log" -ErrorAction SilentlyContinue | Select-String 'widget|notes' | ForEach-Object { Say $_.Line }
Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force

# ---- a task that starts at logon, made without administrator rights
Say '== logon task'
$me = "$env:USERDOMAIN\$env:USERNAME"
$xml = @"
<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>$me</UserId></LogonTrigger></Triggers>
  <Principals><Principal id="Author"><UserId>$me</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>
  <Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>4</Priority></Settings>
  <Actions Context="Author"><Exec><Command>$dir\Kamil.exe</Command><Arguments>--autostart</Arguments></Exec></Actions>
</Task>
"@
[IO.File]::WriteAllText("$dir\task.xml", $xml, [Text.Encoding]::Unicode)
Set-Content "$dir\task.cmd" "whoami /groups | findstr /i Label > $dir\who.txt`r`nschtasks /create /tn KamilLab /xml $dir\task.xml /f > $dir\task.txt 2>&1`r`nschtasks /run /tn KamilLab >> $dir\task.txt 2>&1`r`n" -Encoding ascii
runas /trustlevel:0x20000 "cmd /c $dir\task.cmd" | Out-Null
Start-Sleep 8
Say (Get-Content "$dir\who.txt" -ErrorAction SilentlyContinue); Say (Get-Content "$dir\task.txt" -ErrorAction SilentlyContinue)
$p = Get-Process Kamil -ErrorAction SilentlyContinue | Select-Object -First 1
if ($p) { Say "started by the task: priority class $($p.PriorityClass)" } else { Say 'the task did not start it' }
schtasks /delete /tn KamilLab /f | Out-Null
Get-Process Kamil -ErrorAction SilentlyContinue | Stop-Process -Force
exit 0
