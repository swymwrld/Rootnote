# Rootnote — Hardware & Soldering Guide

## Bill of Materials
- **ESP32 DevKit** (30-pin or 38-pin standard ESP32-WROOM / D0WD board)
- **0.96" I2C OLED Display** (128×64, SSD1306 or SH1106 compatible, 3.3 V)
- **Resistors (1/4 W):**
  - `2× 10 kΩ` *(or `4× 10 kΩ` wired as two `20 kΩ` pairs for gentler leaf loading)*
  - `2× 1 kΩ` *(or `220 Ω`)* series ESD/current-limit resistors for plant clip leads
- **1× Momentary Push Button** (NO tactile switch for enclosure OLED view toggle)
- **2× Crocodile / Electrode Clips** + damped tissue/electrode gel for leaf & soil/leaf contact
- **5 V USB Power Supply / Power Bank**

---

## Pin-to-Pin Connections

| Component | Pin / Terminal | ESP32 Pin | Notes |
|---|---|---|---|
| **OLED Display** | `VCC` | `3V3` | Use `3V3` rail |
| **OLED Display** | `GND` | `GND` | Common ground rail |
| **OLED Display** | `SDA` | `D21` (`GPIO 21`) | I2C Data |
| **OLED Display** | `SCL` / `SCK` | `D22` (`GPIO 22`) | I2C Clock |
| **Enclosure Switch** | Leg 1 | `D27` (`GPIO 27`) | Internal `INPUT_PULLUP` enabled |
| **Enclosure Switch** | Leg 2 *(diagonal on 4-pin)* | `GND` | Common ground rail |
| **Plant Clip 1 (Leaf)** | Lead wire | `D32` (`GPIO 32`) via `1 kΩ` | ADC1 input (Wi-Fi compatible) |
| **Plant Clip 2 (Ref/Soil)** | Lead wire | `D25` (`GPIO 25`) via `1 kΩ` | DAC1 bias + AC conductance probe |

---

## `D32` Resistor Bias Schematic

```text
          3V3
           │
         [10k]  (or two 10k in series = 20k recommended)
           │
  D32 ─────┼─────[ 1k ]──────► Clip 1 (Plant Leaf)
           │
         [10k]  (or two 10k in series = 20k recommended)
           │
          GND

  D25 ───────────[ 1k ]──────► Clip 2 (Soil or 2nd Leaf)

  D27 ───────────[ o o ]─────► GND   (Enclosure Display Toggle Button)
```

---

## Soldering & Enclosure Checklist

1. **Common Ground:** Tie ESP32 `GND`, OLED `GND`, bottom leg of the `D32` divider, and one side of the `D27` switch cleanly to one ground bus.
2. **Avoid Strapping Pins:** Do not connect external hardware to `GPIO 0`, `2`, `5`, `12`, or `15` (`D27` is non-strapping and safe).
3. **Wire Routing:** Keep the `D32` plant wire short and routed away from the ESP32 PCB Wi-Fi antenna end to reduce 50 Hz and RF interference.
4. **Short Check Before Power-On:** Verify with a multimeter that `3V3` and `GND` are not shorted before plugging in USB power.
5. **External Clip Jack (Optional):** If mounting a 3.5 mm jack or binding posts on the enclosure wall, wire Tip → `1 kΩ → D32` and Sleeve/Ring → `1 kΩ → D25`.
