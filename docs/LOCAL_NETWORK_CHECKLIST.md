# Local network checklist

Use this checklist when the panel cannot reach LocalAI.

## 1. Confirm the LocalAI container

On the server:

```bash
docker compose ps
docker compose logs --tail 100
curl http://localhost:8080/v1/models
```

The model list must include the exact IDs configured on the panel.

## 2. Confirm LAN access

From another device on the same network:

```bash
curl http://SERVER_IP:8080/v1/models
```

When an API key is enabled:

```bash
curl http://SERVER_IP:8080/v1/models \
  -H "Authorization: Bearer YOUR_KEY"
```

A successful local test on the server does not prove that the firewall or Wi-Fi routing allows the panel.

## 3. Check panel values

Under **Settings > Server**:

- host: private IPv4 address or LAN hostname only;
- port: normally `8080`;
- API key: empty when LocalAI has no key, otherwise an exact match.

Do not enter `http://`, `https://`, a path or a port in the host field.

Under **Settings > Models**, copy exact identifiers returned by `/v1/models`.

## 4. Check the firewall

Allow inbound TCP port `8080` from the panel IP or trusted device subnet. Do not expose the port through the Internet router.

## 5. Check Wi-Fi isolation

Some guest networks block communication between clients. The panel may show a valid IP address and still be unable to reach the server. Use a trusted LAN/VLAN where the server route is allowed, or add an explicit routed firewall rule.

## 6. Check one service at a time

- `/v1/models` verifies the API and configured model IDs.
- `/v1/chat/completions` verifies chat.
- `/v1/audio/transcriptions` verifies STT.
- `/v1/audio/speech` verifies TTS.

Chat can work while STT or TTS is missing. TTS can remain disabled without affecting typed answers.

## 7. Check shared-server load

When several devices use the server, watch CPU, RAM, VRAM and LocalAI logs. A request can be delayed while another model loads or uses the accelerator. Test again with other clients idle before changing panel firmware.

## 8. Check addressing and VPN routes

- Prefer a DHCP reservation or stable private address for the LocalAI host.
- Recheck the address after a router or server reboot.
- Confirm that a VPN on the server does not block or replace the local-subnet route.
- Do not use `localhost` or `127.0.0.1` on the panel; those addresses refer to the ESP32 itself.

## 9. Read panel diagnostics

Home intentionally hides network addresses. Settings and Health show detailed connection and model state. The serial monitor can provide transport and endpoint diagnostics, but the firmware does not print the Wi-Fi password or API key.
