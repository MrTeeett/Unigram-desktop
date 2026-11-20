param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64'
)

$ErrorActionPreference = 'Stop'
$catalog = Invoke-RestMethod -Uri 'https://developer.microsoft.com/microsoft-edge/api/webview2'
$release = $catalog | Where-Object { $_.version -match '^\d+\.\d+\.\d+\.\d+$' } |
    Sort-Object { [version]$_.version } -Descending | Select-Object -First 1
$download = $release.builds | Where-Object { $_.architecture -eq $Architecture }
if (@($download).Count -ne 1) { throw 'No matching WebView2 Fixed Version runtime' }
$uri = [uri]$download.url
$fileName = "Microsoft.WebView2.FixedVersionRuntime.$($release.version).$Architecture.cab"
if ($uri.Scheme -ne 'https' -or $uri.Host -ne 'msedge.sf.dl.delivery.mp.microsoft.com' -or
    [IO.Path]::GetFileName($uri.AbsolutePath) -ne $fileName) {
    throw 'Unexpected Microsoft runtime download URL'
}

$destination = New-Item -ItemType Directory -Path $OutputDirectory
$cab = Join-Path $destination.FullName $fileName
Invoke-WebRequest -Uri $uri -OutFile $cab
$signature = Get-AuthenticodeSignature -LiteralPath $cab
if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '^CN=Microsoft Corporation,') {
    throw 'WebView2 CAB has no valid Microsoft signature'
}
$expanded = New-Item -ItemType Directory -Path (Join-Path $destination.FullName 'runtime')
& "$env:SystemRoot\System32\expand.exe" $cab '-F:*' $expanded.FullName | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'Cannot expand the WebView2 CAB' }
Remove-Item -LiteralPath $cab
$browser = @(Get-ChildItem -LiteralPath $expanded.FullName -Filter 'msedgewebview2.exe' -File -Recurse)
if ($browser.Count -ne 1 -or -not (Test-Path -LiteralPath (Join-Path $browser[0].DirectoryName 'msedge.dll'))) {
    throw 'Incomplete WebView2 Fixed Version runtime'
}
$signature = Get-AuthenticodeSignature -LiteralPath $browser[0].FullName
if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '^CN=Microsoft Corporation,') {
    throw 'WebView2 executable has no valid Microsoft signature'
}
Write-Host "Microsoft WebView2 Fixed Version $($release.version) ($Architecture) verified"
$browser[0].DirectoryName
