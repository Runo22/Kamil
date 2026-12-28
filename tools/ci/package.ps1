# Checks the Kamil.exe built from a vX.Y.Z tag and packs it for a release:
#   <OutDir>\Kamil.exe, <OutDir>\Kamil-X.Y.Z-x64.zip, <OutDir>\SHA256SUMS.txt
# and writes the release notes (the tag's message, then tools\ci\release-footer.md) to NotesFile.
# Used by the GitHub and the Gitea release workflows. Windows PowerShell 5.1 and PowerShell 7.
#   tools\ci\package.ps1 -Tag v2.2.0 [-Exe out\build\x64-release\Kamil.exe] [-OutDir dist] [-NotesFile release-notes.md]

param(
    [Parameter(Mandatory = $true)] [string] $Tag,
    [string] $Exe = 'out\build\x64-release\Kamil.exe',
    [string] $OutDir = 'dist',
    [string] $NotesFile = 'release-notes.md'
)
$ErrorActionPreference = 'Stop'

function Get-FullPath([string] $Path) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path) }

# git's output as UTF-8 text, whatever the console's code page (or no console at all, as under a runner service).
function Get-GitText([string] $Arguments) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo 'git', $Arguments
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.StandardOutputEncoding = New-Object System.Text.UTF8Encoding $false
    $psi.WorkingDirectory = (Get-Location).ProviderPath
    $p = [System.Diagnostics.Process]::Start($psi)
    $text = $p.StandardOutput.ReadToEnd()
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) { throw "git $Arguments failed ($($p.ExitCode))" }
    return $text.Trim()
}

if ($Tag -notmatch '^v\d+\.\d+\.\d+$') { throw "Not a vX.Y.Z tag: $Tag" }
$version = $Tag.Substring(1)
$Exe = Get-FullPath $Exe
$OutDir = Get-FullPath $OutDir
$NotesFile = Get-FullPath $NotesFile

# The exe built from the tag must carry exactly that version (X.Y.Z.0), or Kur / Guncelle would
# compare the wrong numbers.
$v = (Get-Item -LiteralPath $Exe).VersionInfo
$got = '{0}.{1}.{2}.{3}' -f $v.FileMajorPart, $v.FileMinorPart, $v.FileBuildPart, $v.FilePrivatePart
if ($got -ne "$version.0") { throw "Kamil.exe is $got, the tag says $version.0" }
Write-Host "Kamil.exe $got"

# Everything in OutDir is published: nothing of an earlier version may be left in it.
if (Test-Path -LiteralPath $OutDir) { Remove-Item -LiteralPath $OutDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exeOut = Join-Path $OutDir 'Kamil.exe'
$zipOut = Join-Path $OutDir "Kamil-$version-x64.zip"
Copy-Item -LiteralPath $Exe -Destination $exeOut -Force

# .NET rather than Compress-Archive / Get-FileHash: those come from script modules that Windows
# PowerShell 5.1 fails to load when it is started from PowerShell 7 (PSModulePath points at 7's).
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if (Test-Path -LiteralPath $zipOut) { Remove-Item -LiteralPath $zipOut -Force }
$zip = [System.IO.Compression.ZipFile]::Open($zipOut, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    $null = [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $exeOut, 'Kamil.exe', [System.IO.Compression.CompressionLevel]::Optimal)
} finally {
    $zip.Dispose()
}

function Get-Sha256([string] $Path) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $stream = [System.IO.File]::OpenRead($Path)
    try { return (($sha.ComputeHash($stream) | ForEach-Object { $_.ToString('x2') }) -join '') }
    finally { $stream.Dispose(); $sha.Dispose() }
}

# "<sha256>  <name>" with LF line ends, as sha256sum -c reads it.
$sums = foreach ($f in $exeOut, $zipOut) {
    '{0}  {1}' -f (Get-Sha256 $f), (Split-Path $f -Leaf)
}
$utf8 = New-Object System.Text.UTF8Encoding $false
[System.IO.File]::WriteAllText((Join-Path $OutDir 'SHA256SUMS.txt'), (($sums -join "`n") + "`n"), $utf8)
$sums | ForEach-Object { Write-Host $_ }

# Release notes: the tag's message (a lightweight tag gives its commit's), then the install note.
$subject = Get-GitText "tag -l --format=%(contents:subject) $Tag"
$body = Get-GitText "tag -l --format=%(contents:body) $Tag"
$message = (@($subject, $body) | Where-Object { $_ }) -join "`n`n"
if (-not $message) { $message = "Kamil $version" }
$footer = [System.IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release-footer.md'), $utf8).Trim()
[System.IO.File]::WriteAllText($NotesFile, "$message`n`n---`n$footer`n", $utf8)
Write-Host "Notes: $NotesFile"
