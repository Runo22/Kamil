# Publishes a Gitea release: creates "Kamil X.Y.Z" for Tag with NotesFile as its text, or, when
# the release exists already, keeps it and replaces its files. Every file in Dir is attached.
# The token comes from the GITEA_RELEASE_TOKEN environment variable (never from the command line).
# Used by .gitea/workflows/release.yml. Windows PowerShell 5.1 and PowerShell 7.
#   tools\ci\gitea-release.ps1 -Server https://gitea.example.com -Repo owner/kamil -Tag v2.2.0 [-Dir dist] [-NotesFile release-notes.md]

param(
    [Parameter(Mandatory = $true)] [string] $Server,
    [Parameter(Mandatory = $true)] [string] $Repo,
    [Parameter(Mandatory = $true)] [string] $Tag,
    [string] $Dir = 'dist',
    [string] $NotesFile = 'release-notes.md'
)
$ErrorActionPreference = 'Stop'

if ($Tag -notmatch '^v\d+\.\d+\.\d+$') { throw "Not a vX.Y.Z tag: $Tag" }
$token = $env:GITEA_RELEASE_TOKEN
if (-not $token) { throw 'GITEA_RELEASE_TOKEN is empty' }
$Dir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Dir)
$NotesFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($NotesFile)
$files = @(Get-ChildItem -LiteralPath $Dir -File)
if ($files.Count -eq 0) { throw "No files in $Dir" }

Add-Type -AssemblyName System.Net.Http
[System.Net.ServicePointManager]::SecurityProtocol = [System.Net.ServicePointManager]::SecurityProtocol -bor [System.Net.SecurityProtocolType]::Tls12
$client = New-Object System.Net.Http.HttpClient
$client.Timeout = [TimeSpan]::FromMinutes(15)
$client.DefaultRequestHeaders.Authorization = New-Object System.Net.Http.Headers.AuthenticationHeaderValue 'token', $token
$client.DefaultRequestHeaders.Accept.Add((New-Object System.Net.Http.Headers.MediaTypeWithQualityHeaderValue 'application/json'))
$api = '{0}/api/v1/repos/{1}' -f $Server.TrimEnd('/'), $Repo

# Returns @{ Status; Text }: no exception for an HTTP error, the caller decides.
function Send-Request([string] $Method, [string] $Url, $Content) {
    $request = New-Object System.Net.Http.HttpRequestMessage (New-Object System.Net.Http.HttpMethod $Method), $Url
    if ($Content) { $request.Content = $Content }
    $response = $client.SendAsync($request).GetAwaiter().GetResult()
    $text = $response.Content.ReadAsStringAsync().GetAwaiter().GetResult()
    return @{ Status = [int]$response.StatusCode; Text = $text }
}

function Read-Json($Response, [string] $What) {
    if ($Response.Status -lt 200 -or $Response.Status -ge 300) {
        throw ('{0}: HTTP {1} {2}' -f $What, $Response.Status, $Response.Text)
    }
    if ($Response.Text) { return ($Response.Text | ConvertFrom-Json) }
}

$version = $Tag.Substring(1)
$r = Send-Request 'GET' "$api/releases/tags/$Tag"
if ($r.Status -eq 404) {
    $utf8 = New-Object System.Text.UTF8Encoding $false
    $notes = [System.IO.File]::ReadAllText($NotesFile, $utf8)
    $json = @{ tag_name = $Tag; name = "Kamil $version"; body = $notes; draft = $false; prerelease = $false } | ConvertTo-Json
    $content = New-Object System.Net.Http.StringContent $json, ([System.Text.Encoding]::UTF8), 'application/json'
    $release = Read-Json (Send-Request 'POST' "$api/releases" $content) 'Create the release'
    Write-Host "Created release $Tag (id $($release.id))"
} else {
    $release = Read-Json $r 'Read the release'
    Write-Host "Release $Tag exists (id $($release.id)): replacing its files"
}

$existing = @(Read-Json (Send-Request 'GET' "$api/releases/$($release.id)/assets") 'List the files' | ForEach-Object { $_ })
foreach ($file in $files) {
    foreach ($old in @($existing | Where-Object { $_.name -eq $file.Name })) {
        $null = Read-Json (Send-Request 'DELETE' "$api/releases/$($release.id)/assets/$($old.id)") "Delete the old $($file.Name)"
    }
    $stream = [System.IO.File]::OpenRead($file.FullName)
    try {
        $part = New-Object System.Net.Http.StreamContent $stream
        $part.Headers.ContentType = New-Object System.Net.Http.Headers.MediaTypeHeaderValue 'application/octet-stream'
        $form = New-Object System.Net.Http.MultipartFormDataContent
        $form.Add($part, 'attachment', $file.Name)
        $url = "$api/releases/$($release.id)/assets?name=" + [Uri]::EscapeDataString($file.Name)
        $asset = Read-Json (Send-Request 'POST' $url $form) "Upload $($file.Name)"
        Write-Host ('Uploaded {0} ({1} bytes)' -f $asset.name, $asset.size)
    } finally {
        $stream.Dispose()
    }
}
Write-Host "Done: $($release.html_url)"
