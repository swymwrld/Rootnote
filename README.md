<div align="center">

# Rootnote

**Turn any living houseplant into a playable synthesizer using an ESP32, basic bench resistors, an OLED screen, and a browser.**

[![Hardware](https://img.shields.io/badge/Hardware-ESP32%20%2B%20SSD1306%20OLED-10b981?style=flat-square)](#circuit--bill-of-materials)
[![Transport](https://img.shields.io/badge/Streaming-WebSockets%20%7C%20HTTP%20%7C%20Web%20Serial-3b82f6?style=flat-square)](#firmware-endpoints)
[![Synth](https://img.shields.io/badge/Engine-Web%20Audio%20API%20(13%20Voices)-a855f7?style=flat-square)](#browser-synthesizer--field-log)
[![License](https://img.shields.io/badge/License-MIT-neutral?style=flat-square)](LICENSE)

![Rootnote running on a houseplant on the workbench](docs/photos/setup-bench.jpg)

</div>

---

## Overview

**Rootnote** is a standalone bio-signal musical instrument built around a standard ESP32 DevKit. It measures micro-volt fluctuations and charge-balanced AC conductance across a plant's leaf and soil at **25 Hz**, plots the live bio-wave on a `128×64` I2C OLED display, and serves an offline-ready Web Audio synthesizer straight from ESP32 flash memory.

Anyone on the same Wi-Fi network can press the tactile push button on the enclosure to flip the OLED to a scannable **QR code**, open the web instrument on their phone or laptop (`http://rootnote.local` or LAN IP), tap **Listen**, and hear the plant play through headphones or a Bluetooth speaker—or plug in via USB for raw high-speed **Web Serial** telemetry and CSV field logging.

---

## Build Gallery

| Workbench Prototype | Perfboard & Display Switch | Leaf Electrode & Damp Tissue |
| :---: | :---: | :---: |
| ![Workbench Setup](docs/photos/setup-bench.jpg) | ![Perfboard Close-up](docs/photos/board-closeup.jpg) | ![Leaf Clip Electrode](docs/photos/leaf-clip.jpg) |

---

## System Architecture

Rootnote splits timing-critical ADC sampling from networking and display rendering across the ESP32's two Xtensa cores via a lock-protected ring buffer (`portMUX_TYPE`):

```mermaid
flowchart LR
  subgraph Plant["Living Plant"]
    L["Leaf Electrode"]
    S["Reference / Soil Clip"]
  end

  subgraph Core1["ESP32 Core 1 — 25 Hz DSP Loop (40 ms)"]
    DAC["D25 DAC1\n1.1 V Bias + ±0.32 V AC Probe"]
    ADC["D32 ADC1\n120 Samples / 20 ms (50 Hz Hum Cancel)"]
    FILT["Dual-EMA Baseline\n+ Hysteresis Lead Detect"]
  end

  subgraph Core0["ESP32 Core 0 — Display & Network"]
    OLED["0.96″ I2C OLED (D21/D22)\nWave Oscilloscope ⇄ QR Page (D27 / BOOT)"]
    HTTP["WebServer :80\nGzipped Flash UI + /live + /qr + /wifi"]
    WS["WebSockets :81\n25 Hz Broadcast"]
  end

  subgraph Client["Phone / Laptop Browser"]
    UI["Web Audio Synth (13 Voices, 6 Scales)\nScale Energy + CSV Field Logger"]
  end

  S --> DAC
  L --> ADC --> FILT
  FILT --> OLED
  FILT --> HTTP
  FILT --> WS
  HTTP --> UI
  WS --> UI
```

---

## Key Features

### 1. Clean Plant Sensing Without Specialized BioAmp Shields
- **50 Hz Mains Hum Rejection (`D32` ADC1):** Each `40 ms` frame averages `120` ADC readings (`40 × 500 µs`) spanning **one exact `20 ms` AC mains period**, cancelling room electrical hum before filtering.
- **Zero-Net-DC Conductance Probe (`D25` DAC1):** Holds the plant near `~1.1 V` and injects 4 balanced `±0.32 V` micro-pulses (`BIAS_HI = 110`, `BIAS_LO = 60`) per cycle so the leaf tissue never polarizes or dries out from DC electrolysis.
- **Adaptive Hysteresis Lead Detection:** Automatically distinguishes a connected leaf (`ACTIVE` / `FLOWING` / `CALM`) from an open floating clip (`NOPLANT`), even through `10 kΩ` divider loading.

### 2. Dual-View `128×64` OLED + Tactile QR Sharing
- **Page 0 — Live Oscilloscope:** Plots a scrolling 128-sample bio-wave trace alongside `W` (wave delta mV), `C` (conductance), `R` (raw rail mV), plant state badge, and active listener count (`G:<n>`).
- **Page 1 — Instant QR Code:** Press the enclosure push button on **`D27`** (or onboard `BOOT` on `GPIO 0`) to render a live scannable **QR code** pointing straight to the ESP32's LAN IP.

### 3. Browser Synthesizer & Field Log (`web/index.html`)
- **Zero-Internet Flash Hosting:** Packed via `tools/pack_esp_ui.js` (`gzip` level 9 into `firmware/Rootnote/web_app.h`, CDN motion scripts automatically stripped for ESP32 flash) so mobile guests load it instantaneously over local Wi-Fi.
- **Dual Network + USB Transport:** Connects over **WebSockets (`:81`)**, gracefully falls back to **`GET /live` polling (`:80`)** on strict mobile networks, and supports **USB Web Serial** (`115200` baud) on Chrome/Edge desktops.
- **13 Playable Voices:**
  - *Strings:* Acoustic Guitar, 12-String Acoustic, Celtic Harp, Japanese Koto, Sitar (Resonant), Pizzicato Violin, Bowed Strings (Karplus-Strong & physical modeling).
  - *Synths:* Synthwave Lead, Lo-Fi Chill Keys, Acid/Techno 303, Ambient Cosmic Pad, Future/Tropical Pluck, Chiptune (8-Bit).
- **6 Musical Scales:** Minor Pentatonic, Major Pentatonic, Minor, Major, Dorian, and Bhairav—with controls for wave sensitivity, root note, mV range, brightness, space (reverb), ambient pad, and harmonic overtones.
- **Stimulus Logger & CSV Export:** Log plant species, growth stage, run number, and real-time stimulus events via hotkeys **`W`** (Water), **`L`** (Light), and **`M`** (Marker), then export time-stamped traces to `.csv`.

---

## Circuit & Bill of Materials

Built completely from common workbench components:

| Component | Qty | Spec / Notes |
|---|---|---|
| **ESP32 DevKit** | 1 | Standard 30-pin or 38-pin `ESP32-WROOM` / `D0WD` |
| **0.96" I2C OLED** | 1 | `128×64` (`SSD1306` / `SH1106`), `3.3 V` |
| **`10 kΩ` Resistors** | 2 *(or 4)* | Symmetrical mid-rail divider *(or two `20 kΩ` series pairs)* |
| **`1 kΩ` Resistors** | 2 | Series current-limit / ESD protection to plant clips |
| **Push Button** | 1 | Momentary NO tactile switch (`D27 ↔ GND`) |
| **Crocodile Clips** | 2 | Pair with damp paper tissue or electrode gel on leaf & soil |

| Peripheral / Signal | Pin / Rail | ESP32 GPIO | Purpose |
|---|---|---|---|
| **OLED `VCC` / `GND`** | `3V3` / `GND` | Power rails | Display power |
| **OLED `SDA` / `SCL`** | `D21` / `D22` | `GPIO 21` / `GPIO 22` | `400 kHz` I2C bus (`0x3C` or `0x3D`) |
| **Mode Button** | Tactile switch | `GPIO 27` (`D27` ↔ `GND`) | Toggles OLED Waveform ⇄ QR Code |
| **Leaf Clip** | via `1 kΩ` | `GPIO 32` (`D32` / `ADC1_CH4`) | Wi-Fi-safe analog bio-potential input |
| **Ref / Soil Clip** | via `1 kΩ` | `GPIO 25` (`D25` / `DAC1`) | `1.1 V` bias + `±0.32 V` AC conductance probe |

![Rootnote hardware wiring diagram](docs/circuit_diagram.svg)

Full soldering notes and divider schematic are documented in [HARDWARE_WIRING.md](HARDWARE_WIRING.md).

---

## Getting Started

### Prerequisites
- **ESP32 Arduino Core** (`esp32:esp32`, tested on `3.3.12`)
- **WebSockets** library by Markus Sattler (`Links2004/arduinoWebSockets`)
- *(Optional)* **Node.js** to rebuild `web_app.h` after editing `web/index.html`

### 1. Configure Wi-Fi & Flash Firmware
1. Open [`firmware/Rootnote/Rootnote.ino`](firmware/Rootnote/Rootnote.ino) and set `DEFAULT_WIFI_SSID` and `DEFAULT_WIFI_PASS` *(you can also update saved Wi-Fi credentials live later via the UI QR modal without reflashing)*.
2. Flash using Arduino IDE (**Board:** `ESP32 Dev Module`, **Upload Speed:** `921600`) or `arduino-cli`:
   ```bash
   arduino-cli compile --fqbn esp32:esp32:esp32 firmware/Rootnote
   arduino-cli upload -p COM5 --fqbn esp32:esp32:esp32 firmware/Rootnote
   ```

### 2. *(Optional)* Edit & Repack the Web UI
If you modify [`web/index.html`](web/index.html), regenerate [`firmware/Rootnote/web_app.h`](firmware/Rootnote/web_app.h) before flashing:
```bash
node tools/pack_esp_ui.js
```

### 3. *(Optional)* Desktop Preview / USB Web Serial Mode
To run the full desktop UI (`Vanta.js` fog + `GSAP` + `Lenis`) over USB Serial (`115200` baud) without local Wi-Fi:
```powershell
.\serve.ps1
```
Open `http://localhost:8000` in Chrome or Edge and click **Connect USB**.

---

## Firmware Endpoints

| Endpoint / Port | Method | Response | Description |
|---|---|---|---|
| `/` (`:80`) | `GET` | `text/html` (gzipped) | Serves offline-ready Rootnote web synth UI from flash |
| `/live` (`:80`) | `GET` | `text/plain` | Latest reading fallback (`Seq:<n>,Raw_mV:...,Wave_mV:...,Cond:...`) |
| `/qr` (`:80`) | `GET` | `image/svg+xml` | Crisp SVG QR code pointing to current LAN IP / `rootnote.local` |
| `/status` (`:80`) | `GET` | `application/json` | Wi-Fi SSID, IP, `appUrl`, and connected WebSocket listener count |
| `/wifi` (`:80`) | `POST` | `text/plain` | Saves new `ssid` & `pass` to NVS `Preferences` and reconnects |
| `ws://<ip>:81` | WebSocket | Text frames (`25 Hz`) | Live bio-signal stream broadcast to all listening clients |

---

## Repository Structure

```text
Rootnote/
├── docs/
│   ├── circuit_diagram.svg       # Clean SVG wiring diagram
│   └── photos/                   # Workbench, perfboard & leaf-clip build photos
├── firmware/Rootnote/
│   ├── Rootnote.ino              # Dual-core ESP32 sensing, OLED, mDNS & WebSocket server
│   └── web_app.h                 # Auto-generated gzipped HTML UI stored in PROGMEM
├── tools/
│   └── pack_esp_ui.js            # Strips CDN scripts & compresses web/index.html -> web_app.h
├── web/
│   └── index.html                # Standalone Web Audio synth, oscilloscope, field logger & UI
├── HARDWARE_WIRING.md            # Detailed BOM, GPIO table & soldering checklist
├── serve.ps1                     # Local PowerShell server for Chrome/Edge USB Web Serial
└── LICENSE                       # MIT License
```

---

## Inspiration & Credits

Built with curiosity, everyday lab parts, and experimentation during a hardware build sprint at **MakersAsylum, Goa**.

- Inspired by **[PlantWave](https://www.plantwave.com/)** and the wider DIY plant bio-sonification community
- **[Links2004/arduinoWebSockets](https://github.com/Links2004/arduinoWebSockets)** — real-time ESP32 WebSocket telemetry
- **ESP-IDF `qrcode`** — on-device OLED & SVG QR code rendering
- **[Vanta.js](https://www.vantajs.com/)**, **[GSAP](https://gsap.com/)**, **[Lenis](https://lenis.darkroom.engineering/)** — atmospheric desktop UI motion (gracefully stripped by `pack_esp_ui.js` for instant ESP32 mobile loading)

---

## License

Released under the [MIT License](LICENSE). Remix it, solder your own node, and listen to your plants.
