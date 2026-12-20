param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [int]$Worker = 0,
    [int]$Workers = 1,
    [string]$Voice = 'Microsoft Huihui Desktop'
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$jobs = Get-Content -LiteralPath (Join-Path $OutputDirectory 'synthesis-jobs.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$waveDirectory = Join-Path $OutputDirectory 'wav'
New-Item -ItemType Directory -Force -Path $waveDirectory | Out-Null
$speaker = New-Object System.Speech.Synthesis.SpeechSynthesizer
$n = 0
$errors = 0
try {
    $speaker.SelectVoice($Voice)
    $speaker.Rate = -2
    $speaker.Volume = 95
    for ($i = $Worker; $i -lt $jobs.Count; $i += $Workers) {
        $job = $jobs[$i]
        $output = Join-Path (Join-Path $OutputDirectory 'public') $job.audio
        $wave = Join-Path $waveDirectory "$i.wav"
        if ((Test-Path -LiteralPath $output) -or (Test-Path -LiteralPath $wave)) { continue }
        $temporary = Join-Path $waveDirectory "$i.tmp.wav"
        try {
            $speaker.SetOutputToWaveFile($temporary)
            $speaker.SpeakSsml($job.ssml)
            $speaker.SetOutputToNull()
            Move-Item -LiteralPath $temporary -Destination $wave -Force
            $n++
            if ($n % 100 -eq 0) { Write-Output "worker ${Worker}: $n recordings" }
        } catch {
            $speaker.SetOutputToNull()
            if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
            Write-Output ("failed " + $i + " " + $job.audio + " " + $_.Exception.Message)
            $errors++
        }
    }
} finally {
    $speaker.Dispose()
}
Write-Output "worker ${Worker}: synthesized $n recordings, $errors failures"
if ($errors) { exit 1 }
