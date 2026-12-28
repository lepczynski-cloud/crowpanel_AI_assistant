param(
    [switch]$Refresh
)

$ErrorActionPreference = 'Stop'

if (-not (Get-Command docker -ErrorAction SilentlyContinue)) {
    throw 'Docker Desktop or Docker Engine is required.'
}

docker compose version | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw 'The Docker Compose plugin is required.'
}

$runtimeRoot = if ($env:LOCALAI_HOME) {
    $env:LOCALAI_HOME
} elseif ($env:LOCALAPPDATA) {
    Join-Path $env:LOCALAPPDATA 'LocalDeskAI\LocalAI'
} else {
    Join-Path $HOME '.local\share\local-desk-ai\localai'
}

New-Item -ItemType Directory -Force -Path $runtimeRoot | Out-Null
$composeFile = Join-Path $runtimeRoot 'docker-compose.yaml'

if ($Refresh -or -not (Test-Path -LiteralPath $composeFile)) {
    $temporaryFile = "$composeFile.download"
    Write-Host 'Downloading the official LocalAI Docker Compose file...'
    Invoke-WebRequest -UseBasicParsing `
        -Uri 'https://localai.io/install/docker-compose.yaml' `
        -OutFile $temporaryFile
    Move-Item -Force -LiteralPath $temporaryFile -Destination $composeFile
} else {
    Write-Host "Using the existing Compose file: $composeFile"
}

Push-Location $runtimeRoot
try {
    docker compose -f $composeFile pull
    if ($LASTEXITCODE -ne 0) { throw 'Docker Compose could not pull LocalAI.' }

    docker compose -f $composeFile up -d
    if ($LASTEXITCODE -ne 0) { throw 'Docker Compose could not start LocalAI.' }
} finally {
    Pop-Location
}

Write-Host ''
Write-Host 'LocalAI is starting from the official Compose configuration.'
Write-Host 'Open http://localhost:8080 on the server and install the required models.'
Write-Host "Runtime directory: $runtimeRoot"
