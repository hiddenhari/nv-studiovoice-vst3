param(
    [ValidateSet('blackwell','ada','ampere','turing')] [string]$Architecture='blackwell',
    [ValidateSet('denoiser','dereverb','dereverb_denoiser','studio_voice_low_latency','speaker_focus')]
    [string[]]$Effects,
    [switch]$CoreOnly,
    [switch]$List
)
$ErrorActionPreference='Stop'
$project=Split-Path -Parent $PSScriptRoot
$root=Join-Path $project 'external/afx'
$features=Join-Path $root 'features'
$fetch=Join-Path $features 'download_features.ps1'
if ($List) {
    & "$project/afx3-release/bin/voice_probe.exe" $root --list
    exit $LASTEXITCODE
}
if (!$CoreOnly -and !$Effects) { throw 'Choose -CoreOnly, -Effects or -List' }
if ($CoreOnly) {
    $archive='2026-08-24_NVIDIA_AFX_SDK_Win_Core_v3.0.0.51_x64.zip'
    $zip=Join-Path "$project/downloads" $archive
    $entry=Import-Csv "$project/SDK-downloads.csv" | Where-Object Expected -eq $archive
    if (!$entry -or (Get-FileHash -LiteralPath $zip).Hash -ne $entry.SHA256) { throw 'Core SHA256 mismatch' }
    Expand-Archive -LiteralPath $zip -DestinationPath $root -Force
}
if ($Effects) {
    if (!(Test-Path $fetch)) { throw 'Install core first with -CoreOnly' }
    if (!$env:NGC_CLI_API_KEY -and !$env:NGC_API_KEY) { throw 'Set NGC_CLI_API_KEY for NVIDIA downloads' }
    $names=($Effects | ForEach-Object { $_.ToLowerInvariant()+'-48k' }) -join ','
    & powershell.exe -NoProfile -File $fetch -Version 3.0.0 -GPU_Architecture $Architecture -Effects $names -Output_Directory $features
    if ($LASTEXITCODE) { throw "NVIDIA downloader failed: $LASTEXITCODE" }
}
Set-Content -Encoding ascii -Path "$root/architecture.txt" -Value $Architecture.ToLowerInvariant()
