# Local network checklist

Use this checklist when Type, Quick, Voice, or Health cannot reach a local service.

## 1. Confirm Ollama on the PC

```powershell
ollama list
Invoke-RestMethod http://127.0.0.1:11434/api/tags
```

From another device on the same LAN, open:

```text
http://YOUR_SERVER_IP:11434/api/tags
```

A JSON model list confirms that Ollama is exposed to the LAN.

## 2. Configure the panel

Under **Settings > Wi-Fi**:

```text
Wi-Fi name       your SSID
Wi-Fi password   your password
```

Tap **Reconnect** after changing Wi-Fi credentials.

Under **Settings > Servers**:

```text
Server host      private IP or LAN hostname only
Local AI port    11434
Voice port       8080
```

Enter only a host or IP in **Server host**. Select the model and reply language under **Settings > Assistant**.

Example (replace the documentation-only address with your own LAN IP):

```text
192.0.2.10
```

Incorrect:

```text
http://192.0.2.10
192.0.2.10:11434
http://192.0.2.10:11434/api/generate
```

## 3. Confirm the on-demand Voice server

Double-click:

```text
START_VOICE_SERVER.cmd
```

Wait for:

```text
faster-whisper is ready.
Piper TTS is ready.
Application startup complete.
```

Then open from another LAN device:

```text
http://YOUR_SERVER_IP:8080/health
```

The panel does not need to be restarted when Voice is started later. Tap **Voice** again or run **Settings > Health**.

## 4. Windows Firewall

Allow inbound TCP connections from the private/local subnet to:

```text
11434  Ollama
8080   optional Voice server
```

Keep the Windows network profile set to Private for a trusted home LAN. Restrict inbound rules to the panel IP where possible; never forward these ports to the Internet. Local HTTP APIs are not authenticated or encrypted.

## 5. Router and Wi-Fi

- Keep the panel and AI computer on the same reachable LAN.
- Disable AP isolation, client isolation, or guest-network isolation.
- Check whether a VPN blocks local-subnet traffic.
- Use the computer's current private IP; DHCP may change it after a reboot.

## 6. Read panel diagnostics

Home intentionally hides addresses. Detailed values are available only under **Settings**; private Serial diagnostics are disabled by default.
