# Project 04 — LCD1602 Lyric Subtitle Animator (Transitions, Animations & Custom Emojis)

> **Status:** Circuit Diagram Verified — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, 3.3V-only GPIOs, onboard RGB mood LED, Wi-Fi ready)
> **Power:** Single USB-C cable (`3V3` → 3.3V rail; `VBUS` → 5V rail for LCD1602 & level shifters).

---

## What This Circuit Drives

* **LCD1602 (16×2 characters):** Displays chunked word-by-word lyrics (a couple of words at a time) with smooth slide/wipe/typewriter/curtain transitions, bouncing progress animations, and **custom 5×8 pixel emojis** (❤️ ♪ ♫ ✨ ★ 🔥 ☺ ☾) loaded dynamically into the LCD's CGRAM.
* **KY-004 Tactile Button (3.3V):** Tap to Play/Pause or skip to the next lyric/transition demo; long-press to replay from the start.
* **Onboard RGB LED (Zero extra wires!):** Syncs ambient color moods to the current lyric line and emoji.
* **Bonus Upgrade Compatibility:** Uses the exact same LCD1602 pins (`A0, A1, A3, A4, A5, A6`) as `01_usb_macro_deck`, so you won't need to rewire the LCD later!

---

## Bill of Materials (From Your Kits)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 1 | Arduino Nano ESP32 (with headers) | Nano ESP32 | 3.3V-only GPIOs! |
| 1 | LCD1602 (16-pin parallel) | ELEGOO 37-in-1 | 5V logic, 4-bit write-only mode |
| 1 | KY-004 Tactile Button Module | ELEGOO 37-in-1 | Play/Pause / Next demo (**3.3V only**) |
| 2 | 4-Ch Bi-Directional Logic Level Converters | 5-Pack Shifters | Shifts all 6 LCD signals (3.3V ↔ 5V) |
| 1 | `10kΩ` Resistor (1/4W) | Resistor Kit | Top leg of LCD contrast divider (`5V` → `V0`) |
| 1 | `1kΩ` Resistor (1/4W) | Resistor Kit | Bottom leg of LCD contrast divider (`V0` → `GND`); swap to `470Ω` or `2.2kΩ` if you want darker/lighter contrast |
| 1 | `220Ω` Resistor (1/4W) | Resistor Kit | LCD backlight current limiter (`5V` → Pin 15 `A`) |
| 1 | 830-pt Breadboard & Jumper Wires | HUAREW Kit | Top `+` rail = `3.3V`, Bottom `+` rail = `5V`, tie both `−` rails to `GND` |

---

## Visual Block & Signal Diagram

```mermaid
flowchart LR
    subgraph RAILS["Breadboard Power Rails (from Nano ESP32 USB-C)"]
        V3["Top + Rail: 3.3V (from 3V3)"]
        V5["Bottom + Rail: 5V (from VBUS)"]
        GND["Both - Rails Tied Together: Common GND"]
    end

    subgraph MCU["Arduino Nano ESP32 (3.3V Logic ONLY)"]
        BTN_P["D2 (GPIO5) ← Play/Pause"]
        LCD_A["A0 (GPIO1) → RS\nA1 (GPIO2) → E\nA3 (GPIO4) → D4\nA4 (GPIO11) → D5"]
        LCD_B["A5 (GPIO12) → D6\nA6 (GPIO13) → D7"]
    end

    subgraph BTN["3.3V Control"]
        KY["KY-004 Button\n(+ to 3.3V, - to GND)"]
    end

    subgraph SHIFTERS["2x 4-Ch Level Shifters (LV=3.3V, HV=5V, GND=GND)"]
        LS1["Shifter A (Ch 1-4)\nRS, E, D4, D5"]
        LS2["Shifter B (Ch 1-2)\nD6, D7"]
    end

    subgraph DISP["LCD1602 (5V Display — 16 Pins)"]
        LCD["1:VSS=GND  |  2:VDD=5V\n3:V0 = 10kΩ(5V) / 1kΩ(GND)\n5:RW=GND (Write-Only)\n15:A = 5V via 220Ω  |  16:K=GND"]
    end

    V3 --> KY
    KY -- "S (3.3V)" --> BTN_P
    LCD_A -- "3.3V" --> LS1
    LCD_B -- "3.3V" --> LS2
    V3 --> LS1
    V3 --> LS2
    V5 --> LS1
    V5 --> LS2
    LS1 -- "5V" --> LCD
    LS2 -- "5V" --> LCD
    V5 --> LCD
```

### LCD1602 Contrast Divider & Backlight Detail
```text
   5V Rail (VBUS) ──┬── [ 10kΩ ] ──┬──► LCD Pin 3 (V0 Contrast, ≈ 0.45V)
                    │              │
                    │           [ 1kΩ ]
                    │              │
                    │             GND
                    │
                    └── [ 220Ω ] ─────► LCD Pin 15 (A Backlight +)
                                        LCD Pin 16 (K Backlight -) ──► GND
```

---

## Complete Pin-by-Pin Wiring Table

### 1. Breadboard Power Rails (Wire These First!)
| Nano ESP32 Pin | Breadboard Rail | Notes |
| --- | --- | --- |
| `3V3` | Top `+` rail (**3.3V Rail**) | Powers KY-004 button & both Shifter `LV` pins |
| `VBUS` | Bottom `+` rail (**5V Rail**) | Provides 5V over USB-C; powers LCD1602 & both Shifter `HV` pins |
| `GND` | Top `−` rail **bridged to** Bottom `−` rail | **Common Ground** across all modules |

### 2. KY-004 Tactile Button (Play / Pause / Next — Direct 3.3V)
| KY-004 Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- |
| `-` (GND) | `GND` rail | — | — |
| Middle (`+`) | **3.3V Rail** | — | Keep strictly at 3.3V |
| `S` (Signal) | `D2` | GPIO5 | Active-LOW when pressed |

### 3. Logic Level Shifters A & B (3.3V ↔ 5V)
*On **both** shifters: connect `LV` → **3.3V Rail**, `HV` → **5V Rail**, and both `GND` pins → **`GND` rail**.*

| Shifter & Channel | Low Side (`LVx`) → Nano ESP32 | ESP32-S3 GPIO | High Side (`HVx`) → LCD1602 Pin |
| --- | --- | --- | --- |
| **Shifter A — Ch 1** | `LV1` → `A0` | GPIO1 | `HV1` → LCD Pin 4 (`RS`) |
| **Shifter A — Ch 2** | `LV2` → `A1` | GPIO2 | `HV2` → LCD Pin 6 (`E`) |
| **Shifter A — Ch 3** | `LV3` → `A3` *(skip `A2`!)* | GPIO4 | `HV3` → LCD Pin 11 (`D4`) |
| **Shifter A — Ch 4** | `LV4` → `A4` | GPIO11 | `HV4` → LCD Pin 12 (`D5`) |
| **Shifter B — Ch 1** | `LV1` → `A5` | GPIO12 | `HV1` → LCD Pin 13 (`D6`) |
| **Shifter B — Ch 2** | `LV2` → `A6` | GPIO13 | `HV2` → LCD Pin 14 (`D7`) |

### 4. LCD1602 Header (All 16 Pins — Left to Right)
```text
[1:VSS] [2:VDD] [3:V0] [4:RS] [5:RW] [6:E] [7:D0] [8:D1] [9:D2] [10:D3] [11:D4] [12:D5] [13:D6] [14:D7] [15:A] [16:K]
```

| LCD Pin | Name | Connect To | Notes |
| --- | --- | --- | --- |
| 1 | `VSS` | `GND` rail | Logic ground |
| 2 | `VDD` | **5V Rail (`VBUS`)** | 5V logic supply |
| 3 | `V0` | Junction of `10kΩ` (to 5V) + `1kΩ` (to GND) | Contrast ≈ `0.45V` (no potentiometer required) |
| 4 | `RS` | Shifter A `HV1` | Register Select |
| 5 | `RW` | **`GND` rail** | Write-only mode (never outputs 5V back) |
| 6 | `E` | Shifter A `HV2` | Enable strobe |
| 7–10 | `D0`–`D3` | *Leave unconnected* | Not used in 4-bit mode |
| 11 | `D4` | Shifter A `HV3` | Data bit 4 |
| 12 | `D5` | Shifter A `HV4` | Data bit 5 |
| 13 | `D6` | Shifter B `HV1` | Data bit 6 |
| 14 | `D7` | Shifter B `HV2` | Data bit 7 |
| 15 | `A` | **5V Rail** via **`220Ω` resistor** | Backlight Anode (+) (~9 mA safe) |
| 16 | `K` | `GND` rail | Backlight Cathode (−) |

---

---

## Minimal Direct Wiring Option (Just Nano ESP32 + LCD1602 + 2–3 Resistors)

Because LCD Pin 5 (`RW`) is permanently tied to **`GND`** (write-only mode), the LCD1602 never drives 5V back into the Nano ESP32. That means you can skip both level shifters and the button and wire the 6 signal pins **directly** (works with the exact same flashed firmware—no code change needed!):

| LCD1602 Pin | Name | Direct Connection |
| --- | --- | --- |
| 1 | `VSS` | Nano `GND` |
| 2 | `VDD` | Nano `VBUS` (5V) |
| 3 | `V0` (Contrast) | `1kΩ` resistor → `GND` *(or `10kΩ` to `VBUS` + `1kΩ` to `GND`)* |
| 4 | `RS` | Nano **`A0`** |
| 5 | `RW` | Nano **`GND`** *(CRITICAL — keeps LCD write-only!)* |
| 6 | `E` | Nano **`A1`** |
| 7–10 | `D0–D3` | *Leave unconnected* |
| 11 | `D4` | Nano **`A3`** *(skip `A2`)* |
| 12 | `D5` | Nano **`A4`** |
| 13 | `D6` | Nano **`A5`** |
| 14 | `D7` | Nano **`A6`** |
| 15 | `A` (Backlight +) | `220Ω` resistor → Nano `VBUS` (5V) |
| 16 | `K` (Backlight −) | Nano `GND` |

> **Note:** A few 5V LCD1602 clones are borderline at 3.3V logic HIGH (`V_IH ≈ 3.5V`). Most ELEGOO LCD1602 units work cleanly direct; if you see random/garbled symbols, add the 2 level shifters from the full diagram above.

## Pre-Code Hardware Verification Checklist

- [x] **3.3V GPIO safety:** All 6 LCD signals go through 3.3V↔5V level shifters; `RW` is tied to `GND`; KY-004 button runs on `3V3`.
- [x] **Strapping pins avoided:** `A2` (GPIO3) is skipped; `B0`/`B1` are untouched externally.
- [x] **Current limits:** Total 5V load (~12 mA) is tiny compared to USB-C `VBUS`; GPIO pins drive only shifter inputs (< 1 mA).
- [x] **Common ground:** Top and bottom `−` rails are bridged to Nano ESP32 `GND` and all shifter `GND` pins.
- [ ] **User build check:** Confirm top (`3.3V`) and bottom (`5V`) `+` rails are **NOT** connected together, verify `10kΩ` goes to `5V` and `1kΩ` goes to `GND` on Pin 3 (`V0`), and double-check `220Ω` is in series with Pin 15 (`A`).
