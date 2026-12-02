param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../espsoup/main/scout_dual/voice_assets'))
$ErrorActionPreference='Stop'
$toolDirectory=Join-Path $PSScriptRoot 'natural_voice'
if(-not (Test-Path (Join-Path $toolDirectory 'node_modules/kokoro-js'))) {
 & npm --prefix $toolDirectory ci --no-audit --no-fund
 if($LASTEXITCODE -ne 0){throw 'Natural TTS dependency installation failed'}
}
& node (Join-Path $toolDirectory 'generate.mjs') $OutputDirectory
if($LASTEXITCODE -ne 0){throw 'Natural voice generation failed'}
