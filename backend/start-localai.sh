#!/usr/bin/env sh
set -eu

if ! command -v docker >/dev/null 2>&1; then
  echo "Docker Engine or Docker Desktop is required." >&2
  exit 1
fi
if ! docker compose version >/dev/null 2>&1; then
  echo "The Docker Compose plugin is required." >&2
  exit 1
fi
if ! command -v curl >/dev/null 2>&1; then
  echo "curl is required to download the official LocalAI Compose file." >&2
  exit 1
fi

LOCALAI_HOME=${LOCALAI_HOME:-"$HOME/.local/share/local-desk-ai/localai"}
COMPOSE_FILE="$LOCALAI_HOME/docker-compose.yaml"
REFRESH=${1:-}
mkdir -p "$LOCALAI_HOME"

if [ "$REFRESH" = "--refresh" ] || [ ! -f "$COMPOSE_FILE" ]; then
  TEMP_FILE="$COMPOSE_FILE.download"
  echo "Downloading the official LocalAI Docker Compose file..."
  curl -fsSL https://localai.io/install/docker-compose.yaml -o "$TEMP_FILE"
  mv "$TEMP_FILE" "$COMPOSE_FILE"
elif [ -n "$REFRESH" ]; then
  echo "Usage: $0 [--refresh]" >&2
  exit 2
else
  echo "Using the existing Compose file: $COMPOSE_FILE"
fi

cd "$LOCALAI_HOME"
docker compose -f "$COMPOSE_FILE" pull
docker compose -f "$COMPOSE_FILE" up -d

echo
echo "LocalAI is starting from the official Compose configuration."
echo "Open http://localhost:8080 on the server and install the required models."
echo "Runtime directory: $LOCALAI_HOME"
