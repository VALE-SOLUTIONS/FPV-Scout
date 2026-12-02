param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../espsoup/main/scout_dual/voice_assets'))
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Speech
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$synth=[System.Speech.Synthesis.SpeechSynthesizer]::new()
try {
 $synth.SelectVoice('Microsoft Zira Desktop'); $synth.Rate=-1; $synth.Volume=80
 $format=[System.Speech.AudioFormat.SpeechAudioFormatInfo]::new(16000,[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,[System.Speech.AudioFormat.AudioChannel]::Mono)
 $clips=[ordered]@{test='Warning. Voice alerts enabled.';low='Warning. Battery low.';critical='Warning. Battery critical.';link='Warning. C five link lost.';analog='Analog video signal detected.';digital='Digital radio activity.';control='Control link activity.';remote='Remote identification received.'}
 foreach($clip in $clips.GetEnumerator()) {
  $path=Join-Path (Resolve-Path $OutputDirectory) "$($clip.Key).pcm"
  $stream=[System.IO.File]::Create($path)
  try {$synth.SetOutputToAudioStream($stream,$format);$synth.Speak($clip.Value);$synth.SetOutputToNull()} finally {$stream.Dispose()}
  if((Get-Item -LiteralPath $path).Length -lt 3200){throw "Empty speech sample: $($clip.Key)"}
 }
} finally {$synth.Dispose()}
