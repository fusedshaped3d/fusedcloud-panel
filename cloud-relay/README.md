# FusedCloud Independent Relay

Remote monitoring and control for **Bambu Lab (LAN-only)** and **Klipper / Fused OS** printers without FusedOS or Bambu Cloud.

Your **FusedCloud Touch Panel (ESP32-S3)** connects outbound over **TLS MQTT (port 8883)** to any MQTT broker:

## Option A: Free Managed Broker (HiveMQ Cloud Serverless — \$0/month)
1. Create a free cluster at HiveMQ Cloud Serverless (up to 100 connections, 10 GB/month).
2. Create a set of credentials (username + password) in **Access Management**.
3. On the panel: **gear > Cloud Relay**, enable the switch, enter your HiveMQ host, port `8883`, username, and password, then tap **Save & Connect**.

## Option B: Self-Hosted on Oracle Cloud Always-Free VPS (\$0/month)
```bash
cd cloud-relay
docker compose up -d
```
Put a TLS reverse proxy (Caddy / Nginx / Cloudflare) in front of port `1883` / `9001` for `8883` (MQTTS) or `443` (WSS).

## MQTT Topics & Payloads
- **State (Panel → Cloud, retained):** `fusedcloud/<PANEL_ID>/state`
  ```json
  {
    "panel": "TP-3F9A-12C0",
    "fw": "0.15.0",
    "ip": "192.168.1.42",
    "rssi": -58,
    "uptime": 1240,
    "printers": [
      {
        "idx": 0,
        "name": "Workshop P1S",
        "kind": "bambu",
        "model": "P1S",
        "serial": "01P00A...",
        "online": true,
        "job": "printing",
        "progress": 42,
        "layer": 84,
        "total_layers": 200,
        "rem_min": 55,
        "nozzle": 220,
        "nozzle_target": 220,
        "bed": 60,
        "bed_target": 60,
        "fan_part": 80,
        "speed_lvl": 2,
        "file": "benchy.3mf"
      }
    ]
  }
  ```
- **Commands (Cloud → Panel):** `fusedcloud/<PANEL_ID>/cmd`
  ```json
  { "idx": 0, "action": "pause" }
  ```
  Supported `action` values: `pause`, `resume`, `stop`, `nozzle` (`val`: °C), `bed` (`val`: °C), `speed` (`val`: 1–4), `fan` (`val`: 0–100), `light` (`val`: 0 or 1), `gcode` (`text`: `"G28"`).
