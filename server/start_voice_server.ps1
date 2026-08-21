# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

[CmdletBinding()]
param(
    [switch]$Rebuild
)

$ErrorActionPreference = "Stop"
$ScriptRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ScriptRoot

$configPath = Join-Path $ScriptRoot "voice_server.config.ps1"
if (-not (Test-Path $configPath)) {
    throw "Configuration file not found: $configPath"
}
. $configPath
if (-not $VoiceServer) {
    throw "voice_server.config.ps1 did not define `$VoiceServer."
}

$EnvironmentSchema = "v0.5.7-pcm-only-no-pyav-2"
$FasterWhisperVersion = "1.2.1"

function Write-Step([string]$Message) {
    Write-Host "[Local Desk AI] $Message" -ForegroundColor Cyan
}

function Write-WarningLine([string]$Message) {
    Write-Host "[Local Desk AI] Warning: $Message" -ForegroundColor Yellow
}

function Invoke-NativeChecked {
    param(
        [Parameter(Mandatory = $true)][string]$Action,
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @()
    )

    # Windows PowerShell 5.1 can surface stderr from a successful native
    # command as NativeCommandError when ErrorActionPreference is Stop.
    # Keep strict handling for PowerShell cmdlets, but judge native tools by
    # their process exit code instead of by harmless warning text.
    $previousPreference = $ErrorActionPreference
    $nativeException = $null
    $exitCode = 1
    try {
        $ErrorActionPreference = "Continue"
        & $FilePath @Arguments
        $exitCode = $LASTEXITCODE
    }
    catch {
        $nativeException = $_
        if (($LASTEXITCODE -is [int]) -and $LASTEXITCODE -ne 0) {
            $exitCode = $LASTEXITCODE
        }
        else {
            $exitCode = 1
        }
    }
    finally {
        $ErrorActionPreference = $previousPreference
    }

    if ($exitCode -ne 0) {
        if ($nativeException) {
            throw "$Action failed with exit code $exitCode. $($nativeException.Exception.Message)"
        }
        throw "$Action failed with exit code $exitCode."
    }
}

function Test-NativeCommand {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @()
    )

    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        & $FilePath @Arguments *> $null
        return ($LASTEXITCODE -eq 0)
    }
    catch {
        return $false
    }
    finally {
        $ErrorActionPreference = $previousPreference
    }
}

function Remove-PrivateEnvironment([string]$Directory, [string]$Reason) {
    if (Test-Path $Directory) {
        Write-WarningLine "$Reason Recreating the private Voice environment."
        Remove-Item -Recurse -Force $Directory
    }
}

Write-Host ""
Write-Host "Local Desk AI Voice Server" -ForegroundColor White
Write-Host "On-demand local STT and TTS. Close this window or press Ctrl+C to stop it." -ForegroundColor DarkGray
Write-Host ""

$venvDirectory = Join-Path $ScriptRoot ".venv"
$venvPython = Join-Path $venvDirectory "Scripts\python.exe"
$schemaMarker = Join-Path $venvDirectory ".voice-environment-schema"

if ($Rebuild) {
    Remove-PrivateEnvironment $venvDirectory "A manual rebuild was requested."
}
elseif (Test-Path $venvDirectory) {
    $installedSchema = if (Test-Path $schemaMarker) {
        (Get-Content $schemaMarker -Raw).Trim()
    }
    else {
        ""
    }

    if ($installedSchema -ne $EnvironmentSchema) {
        Write-Step "Updating the existing private Voice environment in place."
        Write-Host "Downloaded speech models are preserved and PyAV is not imported." -ForegroundColor DarkGray
    }
}

if (Test-Path $venvPython) {
    try {
        $venvVersion = (& $venvPython -c "import sys; print(f'{sys.version_info.major}.{sys.version_info.minor}')").Trim()
        if ($LASTEXITCODE -ne 0 -or $venvVersion -notin @("3.10", "3.11", "3.12", "3.13")) {
            Remove-PrivateEnvironment $venvDirectory "The existing Python version is unsupported."
        }
        else {
            Write-Step "Using the existing private Python $venvVersion environment."
        }
    }
    catch {
        Remove-PrivateEnvironment $venvDirectory "The existing Python environment is incomplete."
    }
}
elseif (Test-Path $venvDirectory) {
    Remove-PrivateEnvironment $venvDirectory "The existing Python environment is incomplete."
}

if (-not (Test-Path $venvPython)) {
    Write-Step "Creating the private Python environment (first run only)..."
    $pyLauncher = Get-Command "py.exe" -ErrorAction SilentlyContinue
    $pythonLauncher = Get-Command "python.exe" -ErrorAction SilentlyContinue

    if ($pyLauncher) {
        $selectedPython = $null
        foreach ($selector in @("-3.12", "-3.11", "-3.13", "-3.10", "-3")) {
            if (Test-NativeCommand -FilePath $pyLauncher.Source -Arguments @(
                $selector,
                "-c",
                "import sys; print(sys.version)"
            )) {
                $selectedPython = $selector
                break
            }
        }
        if (-not $selectedPython) {
            throw "The Python launcher was found, but no usable Python 3.10-3.13 installation is available."
        }
        Write-Step "Using Python selector $selectedPython."
        Invoke-NativeChecked `
            -Action "Python virtual environment creation" `
            -FilePath $pyLauncher.Source `
            -Arguments @($selectedPython, "-m", "venv", $venvDirectory)
    }
    elseif ($pythonLauncher) {
        Invoke-NativeChecked `
            -Action "Python virtual environment creation" `
            -FilePath $pythonLauncher.Source `
            -Arguments @("-m", "venv", $venvDirectory)
    }
    else {
        throw "Python 3 was not found. Install Python for Windows and run START_VOICE_SERVER.cmd again."
    }
}

$requirementsPath = Join-Path $ScriptRoot "requirements.txt"
$requirementsHash = (Get-FileHash $requirementsPath -Algorithm SHA256).Hash
$dependencyFingerprint = "$EnvironmentSchema|$requirementsHash|faster-whisper=$FasterWhisperVersion"
$requirementsMarker = Join-Path $venvDirectory ".voice-dependencies"
$installedFingerprint = if (Test-Path $requirementsMarker) {
    (Get-Content $requirementsMarker -Raw).Trim()
}
else {
    ""
}

if ($installedFingerprint -ne $dependencyFingerprint) {
    Write-Step "Installing or updating local Voice dependencies..."
    Invoke-NativeChecked `
        -Action "pip bootstrap" `
        -FilePath $venvPython `
        -Arguments @(
            "-m", "pip", "install", "--disable-pip-version-check",
            "--upgrade", "pip", "setuptools", "wheel"
        )

    Invoke-NativeChecked `
        -Action "Voice dependency installation" `
        -FilePath $venvPython `
        -Arguments @(
            "-m", "pip", "install", "--disable-pip-version-check",
            "--prefer-binary", "--upgrade", "-r", $requirementsPath
        )

    # faster-whisper declares PyAV for generic media decoding. The panel sends
    # fixed PCM WAV, which this project decodes with wave + NumPy. Installing
    # faster-whisper without dependency resolution keeps fresh environments
    # PyAV-free. An old PyAV package may remain on disk, but the compatibility
    # layer shadows it before faster-whisper imports and never loads its DLLs.
    Invoke-NativeChecked `
        -Action "faster-whisper installation" `
        -FilePath $venvPython `
        -Arguments @(
            "-m", "pip", "install", "--disable-pip-version-check",
            "--prefer-binary", "--upgrade", "--no-deps",
            "faster-whisper==$FasterWhisperVersion"
        )

    # Do not run `pip uninstall av`. On Windows PowerShell 5.1, pip's harmless
    # "Skipping av as it is not installed" warning is emitted on stderr and can
    # be promoted to NativeCommandError even though pip exits successfully.
    Set-Content -Path $requirementsMarker -Value $dependencyFingerprint -Encoding ASCII
}
else {
    Write-Step "Voice dependencies are already prepared."
}

$verifier = Join-Path $ScriptRoot "verify_voice_environment.py"
Write-Step "Checking the local speech environment..."
$previousPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = "Continue"
    & $venvPython $verifier
    $verifyExitCode = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $previousPreference
}
if ($verifyExitCode -ne 0) {
    throw (
        "Voice environment verification failed. Run " +
        "server\start_voice_server.ps1 -Rebuild, then review the first failed import."
    )
}

# Only mark the environment schema after installation and verification pass.
Set-Content -Path $schemaMarker -Value $EnvironmentSchema -Encoding ASCII

$modelDirectory = Join-Path $ScriptRoot $VoiceServer.WhisperModelDirectory
$modelBinary = Join-Path $modelDirectory "model.bin"
$modelConfig = Join-Path $modelDirectory "config.json"
if (-not (Test-Path $modelBinary) -or -not (Test-Path $modelConfig)) {
    Write-Step "Downloading the local Whisper model (first run only)..."
    Invoke-NativeChecked `
        -Action "Whisper model download" `
        -FilePath $venvPython `
        -Arguments @(
            (Join-Path $ScriptRoot "download_whisper_model.py"),
            "--repository", [string]$VoiceServer.WhisperRepository,
            "--output", $modelDirectory
        )
}

$piperDirectory = Join-Path $ScriptRoot $VoiceServer.PiperModelDirectory
New-Item -ItemType Directory -Force -Path $piperDirectory | Out-Null
$piperModel = Join-Path $piperDirectory ($VoiceServer.PiperVoice + ".onnx")
$piperConfig = $piperModel + ".json"
if (-not (Test-Path $piperModel) -or -not (Test-Path $piperConfig)) {
    Write-Step "Downloading the local English Piper voice (first run only)..."
    Invoke-NativeChecked `
        -Action "Piper voice download" `
        -FilePath $venvPython `
        -Arguments @(
            "-m", "piper.download_voices",
            "--data-dir", $piperDirectory,
            [string]$VoiceServer.PiperVoice
        )
}

$debugDirectory = Join-Path $ScriptRoot $VoiceServer.DebugDirectory
New-Item -ItemType Directory -Force -Path $debugDirectory | Out-Null

$env:OLLAMA_BASE_URL = [string]$VoiceServer.OllamaBaseUrl
$env:WHISPER_MODEL = $modelDirectory
$env:WHISPER_DEVICE = [string]$VoiceServer.WhisperDevice
$env:WHISPER_COMPUTE_TYPE = [string]$VoiceServer.WhisperComputeType
$env:WHISPER_LANGUAGE = [string]$VoiceServer.WhisperLanguage
$env:WHISPER_BEAM_SIZE = [string]$VoiceServer.WhisperBeamSize
$env:WHISPER_VAD_FILTER = [string]$VoiceServer.WhisperVadFilter
$env:WHISPER_NO_SPEECH_THRESHOLD = [string]$VoiceServer.WhisperNoSpeechThreshold
$env:WHISPER_NORMALIZE_AUDIO = [string]$VoiceServer.WhisperNormalizeAudio
$env:WHISPER_TRIM_SILENCE = [string]$VoiceServer.WhisperTrimSilence
$env:WHISPER_RETRY_AUTO_LANGUAGE = [string]$VoiceServer.WhisperRetryAutoLanguage
$env:STT_SAVE_LAST_WAV = [string]$VoiceServer.SaveLastWav
$env:CROWPANEL_DEBUG_DIR = $debugDirectory
$env:PRELOAD_MODELS = [string]$VoiceServer.PreloadModels
$env:PIPER_STARTUP_SELF_TEST = [string]$VoiceServer.PiperStartupSelfTest
$env:PIPER_MODEL = $piperModel
$env:PIPER_CONFIG = $piperConfig
$env:TTS_SAMPLE_RATE_HINT = [string]$VoiceServer.TtsSampleRateHint

$port = [int]$VoiceServer.Port
$listenAddress = [string]$VoiceServer.Host
$existingListener = Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue
if ($existingListener) {
    try {
        $existingHealth = Invoke-RestMethod -Method Get -Uri "http://127.0.0.1:$port/health" -TimeoutSec 3
        if ($existingHealth.name -eq "Local Desk AI Voice Server") {
            Write-Step "The Voice server is already running on port $port."
            Write-Host "You can close this launcher window; the existing server process is unchanged." -ForegroundColor Green
            exit 0
        }
    }
    catch {
        # A different service may be holding the port.
    }
    throw "TCP port $port is already in use by another process. Close it or change Port in server\voice_server.config.ps1."
}

try {
    $null = Invoke-RestMethod -Method Get -Uri "$($VoiceServer.OllamaBaseUrl)/api/tags" -TimeoutSec 3
    Write-Step "Ollama is reachable at $($VoiceServer.OllamaBaseUrl)."
}
catch {
    Write-WarningLine "Ollama is not reachable yet. STT/TTS can start, but AI answers require Ollama."
}

$lanAddress = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object {
        $_.IPAddress -notlike "127.*" -and
        $_.IPAddress -notlike "169.254.*" -and
        $_.AddressState -eq "Preferred"
    } |
    Select-Object -First 1 -ExpandProperty IPAddress

Write-Host ""
Write-Step "Starting on demand; no background service is installed."
Write-Host "The PCM-only STT path does not import PyAV and does not require an App Control exception." -ForegroundColor DarkGray
Write-Host "faster-whisper and Piper load before Uvicorn reports application startup complete." -ForegroundColor DarkGray
if ($lanAddress) {
    Write-Host "Panel health endpoint: http://${lanAddress}:$port/health" -ForegroundColor Green
}
else {
    Write-Host "Panel health endpoint: http://YOUR-PC-IP:$port/health" -ForegroundColor Green
}
Write-Host "Local health endpoint: http://127.0.0.1:$port/health" -ForegroundColor DarkGray
Write-Host "Close this window or press Ctrl+C when you no longer need Voice." -ForegroundColor DarkGray
Write-Host ""

$previousPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = "Continue"
    & $venvPython -m uvicorn local_ai_server:app `
        --host $listenAddress `
        --port $port
    $serverExitCode = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $previousPreference
}
Write-Host ""
if ($serverExitCode -ne 0) {
    Write-Host "[Local Desk AI] The Voice process ended with code $serverExitCode. Review the log above." -ForegroundColor Yellow
}
else {
    Write-Step "Voice server stopped. No background process was installed."
}
exit $serverExitCode
