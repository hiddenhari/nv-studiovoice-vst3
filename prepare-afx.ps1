param([switch]$HeadersOnly)
$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot 'external/afx'
$feature = Join-Path $root 'features/nvafxstudiovoicelowlatency'
$manifest = Import-Csv "$PSScriptRoot/SDK-downloads.csv"
function Verified($name) {
    $path = Join-Path "$PSScriptRoot/downloads" $name
    $entry = $manifest | Where-Object Expected -eq $name
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing: $path" }
    if ((Get-FileHash -LiteralPath $path).Hash -ne $entry.SHA256) { throw "Unexpected SHA256: $name" }
    if ($entry.MatchedNvidiaMD5 -and (Get-FileHash -LiteralPath $path -Algorithm MD5).Hash -ne $entry.MatchedNvidiaMD5) {
        throw "Unexpected MD5: $name"
    }
    return $path
}
$header = Verified 'nvAFXStudioVoiceLowLatency.h'
if (!$HeadersOnly) {
    $dll = Verified 'nvafxstudiovoicelowlatency.dll'
    $model = Verified 'studio_voice_low_latency_48k.trtpkg'
}
$archive = Verified '2026-08-24_NVIDIA_AFX_SDK_Win_Core_v3.0.0.51_x64.zip'
New-Item -Force -ItemType Directory "$root/include","$feature/include" | Out-Null
Copy-Item $header "$feature/include/"
if ($HeadersOnly) {
    $zip = [IO.Compression.ZipFile]::OpenRead($archive)
    try {
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('include/nvAudioEffects.h'), "$root/include/nvAudioEffects.h", $true)
    } finally { $zip.Dispose() }
} else {
    Expand-Archive -LiteralPath $archive -DestinationPath $root -Force
    New-Item -Force -ItemType Directory "$feature/bin","$feature/models/blackwell" | Out-Null
    Copy-Item $dll "$feature/bin/"
    Copy-Item $model "$feature/models/blackwell/"
}
