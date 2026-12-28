# LocalAI Docker setup

This guide follows the [official LocalAI container workflow](https://localai.io/docs/start/install/containers/) and starts one LocalAI service for the CrowPanel S3, the Elecrow camera assistant and other compatible clients. Docker is the recommended backend path for this repository.

The panel does not need Ollama, a Python virtual environment, faster-whisper or Piper installed directly on the host. LocalAI provides the API and loads the selected backends inside its container environment.

## 1. Requirements

Install:

- Docker Desktop on Windows or macOS, or Docker Engine on Linux;
- the Docker Compose plugin;
- a host that is reachable from the panel over the local network;
- enough RAM, VRAM and disk space for the selected models.

Confirm Docker Compose:

```bash
docker compose version
```

## 2. Start the official Compose stack

Create a directory for the LocalAI runtime, download the official file and start it:

```bash
mkdir localai
cd localai
curl -fsSL https://localai.io/install/docker-compose.yaml -o docker-compose.yaml
docker compose up -d
```

Open:

```text
http://localhost:8080
```

The official Compose setup stores models, backends, settings and application data in persistent volumes. Recreating the container does not normally delete those volumes.

Do not run `docker compose down -v` during a routine update. The `-v` option removes the named volumes and their data.

## 3. Choose CPU or GPU

The downloaded Compose file starts with the CPU image. To use acceleration, select the image for the host and enable the matching device configuration in the official file.

| Hardware | Official image tag |
|---|---|
| CPU only | `localai/localai:latest` |
| NVIDIA CUDA 12 | `localai/localai:latest-gpu-nvidia-cuda-12` |
| NVIDIA CUDA 13 | `localai/localai:latest-gpu-nvidia-cuda-13` |
| AMD ROCm | `localai/localai:latest-gpu-hipblas` |
| Intel GPU | `localai/localai:latest-gpu-intel` |
| Vulkan | `localai/localai:latest-gpu-vulkan` |

For NVIDIA, Docker must have access to the GPU. On Windows this normally means Docker Desktop with a supported WSL2 and NVIDIA setup. Confirm container GPU access before diagnosing the panel.

The moving `latest` tag is useful for initial testing. After the system works, pin a tested LocalAI version or image digest when reproducibility is important.

## 4. Check the service

Container state:

```bash
docker compose ps
```

Logs:

```bash
docker compose logs -f
```

API and installed-model check:

```bash
curl http://localhost:8080/v1/models
```

The panel depends on `/v1/models`, not on a LocalAI-specific readiness route. Some LocalAI builds also expose `/readyz` for process diagnostics, but it is not required by this project. When testing from another computer, replace `localhost` with the server private IP address.

## 5. Install models

Open **Models** in the LocalAI web interface and install only the capabilities you need.

Suggested starting IDs:

| Capability | Example | Required by panel |
|---|---|---|
| Chat | `gemma-4-e2b-it-qat-q4_0` | Yes |
| Speech-to-text | `whisper-1` | Only for microphone input |
| Text-to-speech | `pocket-tts` | Only for spoken replies |
| TTS voice | `alba` | Optional Pocket TTS example |
| Vision | `moondream2-20250414` | Camera project only |

These are examples, not mandatory choices. Select models suitable for the host. A small chat model is easier to start, while a larger model can improve answers but needs more memory and can increase latency.

After installation, copy the exact IDs returned by:

```bash
curl http://localhost:8080/v1/models
```

The panel health screen checks the configured IDs against this list, not actual inference. A listed model is not a guarantee of a successful generation. An HTTP response with a chat error is shown as Check, not Offline.

## 6. Test each API independently

### Chat

```bash
curl http://localhost:8080/v1/chat/completions \
  -H "Content-Type: application/json" \
  -d '{
    "model": "gemma-4-e2b-it-qat-q4_0",
    "messages": [
      {"role": "system", "content": "Always answer in clear, natural English. English is the default language. Be concise enough for an 800x480 desk display unless the user explicitly asks for detail. Do not switch languages unless asked."},
      {"role": "user", "content": "Reply with OK"}
    ],
    "stream": false,
    "temperature": 0.6,
    "max_tokens": 768,
    "metadata": {"enable_thinking": "false"}
  }'
```

### Speech-to-text

```bash
curl http://localhost:8080/v1/audio/transcriptions \
  -F "model=whisper-1" \
  -F "language=en" \
  -F "response_format=json" \
  -F "file=@sample.wav"
```

### Text-to-speech

```bash
curl http://localhost:8080/v1/audio/speech \
  -H "Content-Type: application/json" \
  -d '{
    "model": "pocket-tts",
    "voice": "alba",
    "input": "Local Desk AI is ready.",
    "response_format": "wav",
    "language": "en"
  }' \
  --output answer.wav
```

Test chat, STT and TTS separately before enabling all three on the panel. This makes model, audio and network problems easier to distinguish.

## 7. Configure the panel

Use the server LAN address, not `localhost`:

```text
LocalAI host: 192.168.1.20
LocalAI port: 8080
```

On the panel:

1. save the Wi-Fi network and reconnect;
2. enter the LocalAI host and port under **Settings > Server**;
3. enter an API key only when authentication is enabled;
4. enter the exact model IDs under **Settings > Models**;
5. configure language, TTS and the optional voice under **Settings > Voice**;
6. run **Health**;
7. test typed chat, microphone transcription and TTS separately.

Do not include `http://`, `/v1` or an endpoint path in the host field.

## 8. English and Polish

The simplest verified speech setup uses English with Pocket TTS and the `alba` voice.

The panel can also request:

- Polish answers from the chat model;
- Polish transcription by sending `language=pl` to STT;
- Polish speech synthesis by sending `language=pl` to TTS.

The selected models still need to support Polish. Pocket TTS is not the recommended Polish voice path. Install a Polish-capable LocalAI TTS configuration and enter its model ID. The voice field can be empty when that backend uses its own default voice.

The Polish guide is in [POLISH_SETUP.md](POLISH_SETUP.md).

## 9. Optional API protection

A simple shared key can be configured through the LocalAI environment:

```text
LOCALAI_API_KEY=replace-with-a-private-key
```

The panel sends:

```text
Authorization: Bearer YOUR_KEY
```

A key controls access but does not encrypt HTTP traffic. Keep LocalAI on a trusted LAN or isolated VLAN. The current panel firmware uses HTTP and should not communicate across an untrusted network.

For multiple human users, roles, individual keys and usage tracking, use the full LocalAI authentication mode instead of treating one shared key as a complete security boundary.

## 10. Several devices on one server

Point each device to the same IP address and port:

```text
LocalAI:          192.168.1.20:8080
CrowPanel S3:     chat + STT + TTS
AI camera:        chat + vision + STT + TTS
Future P4 panel:  capabilities selected by its own firmware
```

The devices do not need to use the same hardware or the same chat model. The server needs the union of capabilities selected by all clients.

Monitor:

- model cold-start time;
- simultaneous CPU, RAM and VRAM use;
- latency with two or more devices;
- behavior when one model is unavailable;
- recovery after a container or host restart.

When workloads interfere with each other, split them between separate LocalAI instances or hosts.

## 11. Update LocalAI

In the directory containing `docker-compose.yaml`:

```bash
docker compose pull
docker compose up -d
```

Read the LocalAI release notes before a major upgrade. Keep a copy of the tested Compose configuration and do not delete the persistent volumes during a normal update.

## 12. Network and firewall

Allow inbound TCP port `8080` only from trusted clients or the trusted device subnet. Do not add router port forwarding for LocalAI.

Guest Wi-Fi client isolation can allow internet access while blocking communication between the panel and the server. Place both devices in a network where local traffic is permitted, or add an explicit routed firewall rule.

## 13. Troubleshooting

### The panel reports API offline

1. Open `http://SERVER_IP:8080` from another LAN device.
2. Run `curl http://SERVER_IP:8080/v1/models`.
3. Check `docker compose ps` and `docker compose logs -f`.
4. Confirm the panel host field contains only an IP address or hostname.
5. Check the host firewall and Wi-Fi client isolation.

### API works but a model is missing

Copy the exact identifier returned by `/v1/models`. Display names and gallery names are not always identical to the API model ID.

### LocalAI is online but chat returns no answer

1. Verify the exact configured chat model ID using `/v1/models`, even when the LocalAI WebUI has a different default model.
2. Run the chat API example above with that model ID. Check `choices[0].message.content`, `choices[0].finish_reason` and `usage` in the JSON reply. If an API key is enabled, include the same `Authorization: Bearer ...` header used by the panel.
3. An empty content field with `finish_reason: length` or a populated `reasoning_content` can mean that the entire token budget was spent before a visible answer was generated. Firmware 0.6.5 requests `metadata.enable_thinking: "false"` and 768 tokens, then retries once with 1536 tokens when appropriate. Model/backend support for that metadata depends on the LocalAI version.
4. If the response is still empty, inspect `docker compose logs --tail=100` from the directory containing the Compose file. Try the same API request with a known working instruction model, or disable thinking in the selected model configuration if appropriate. Recent LocalAI versions support `reasoning: {disable: true}` in the model YAML; restart LocalAI after modifying the configuration. This model-level setting affects every client using that model, not just the panel. See the [LocalAI model configuration documentation](https://localai.io/docs/models/model-configuration/).
5. The panel's serial monitor at 115200 baud reports HTTP status, finish reason, content length and token counts. It does not print the private conversation or API key.

Health checks `/v1/models` only. If the last generation failed, the panel remains in Check until a successful generation or changed settings. Voice transcription can still work independently.

### The first request is slow

A backend or model may still be downloading or loading. Check LocalAI logs. Later requests are often faster while the model remains loaded.

### Chat works but voice does not

STT and TTS are separate capabilities. Check `whisper-1` and the selected TTS model independently. Disable spoken replies while diagnosing TTS. Typed chat can continue to work without either audio model.

## Native LocalAI alternative

A non-container LocalAI installation can work when it exposes the same routes. It is an advanced alternative and not the primary workflow documented by this repository. Manual Ollama installation and the old custom Python voice server are not used by version 0.6.x.
