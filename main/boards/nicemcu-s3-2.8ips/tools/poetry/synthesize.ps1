param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$Ffmpeg,
    [string]$Voice = 'Microsoft Huihui Desktop'
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$jobs = Get-Content -LiteralPath (Join-Path $OutputDirectory 'synthesis-jobs.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$waveDirectory = Join-Path $OutputDirectory 'wav'
New-Item -ItemType Directory -Force -Path $waveDirectory | Out-Null
$speaker = New-Object System.Speech.Synthesis.SpeechSynthesizer
try {
    $speaker.SelectVoice($Voice)
    $speaker.Rate = -2
    $speaker.Volume = 95
    $count = 0
    foreach ($job in $jobs) {
        $output = Join-Path (Join-Path $OutputDirectory 'public') $job.audio
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
        $wave = Join-Path $waveDirectory ($job.audio.Replace('/','_') + '.wav')
        $speaker.SetOutputToWaveFile($wave)
        $speaker.SpeakSsml($job.ssml)
        $speaker.SetOutputToNull()
        & $Ffmpeg -nostdin -hide_banner -loglevel error -y -i $wave -ar 24000 -ac 1 -c:a libopus -b:a 24k -frame_duration 60 -application audio $output
        if ($LASTEXITCODE -ne 0) { throw "Opus encoding failed: $output" }
        $count++
    }
    Write-Output "Generated $count explicit-pinyin Opus recordings."
}
finally {
    $speaker.Dispose()
}
