# Project 01 — USB Macro Deck + Rotary Scrub Knob + LCD1602

> **Status:** Circuit Diagram Ready — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, 3.3V logic, USB-C native HID)
> **Power:** Single USB-C cable from your PC (`3V3` powers 3.3V logic; `VBUS` supplies 5V for the LCD1602 and level shifters).

---

## Bill of Materials (From Your Kits)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 1 | Arduino Nano ESP32 (with headers) | Nano ESP32 | 3.3V-only GPIOs! |
| 1 | 4×4 Membrane Switch Keypad | ELEGOO 37-in-1 | 8-pin passive matrix |
| 1 | KY-040 Rotary Encoder Module | ELEGOO 37-in-1 | **Must be powered from 3.3V** |
| 1 | LCD1602 (16-pin parallel) | ELEGOO 37-in-1 | 5V logic, 4-bit write-only mode |
| 2 | 4-Ch Bi-Directional Logic Level Converters | 5-Pack Shifters | Shifts 6 LCD signals (3.3V ↔ 5V) |
| 1 | `10kΩ` Resistor (1/4W) | Resistor Kit | Top of LCD contrast divider |
| 1 | `1kΩ` Resistor (1/4W) | Resistor Kit | Bottom of LCD contrast divider (swap to `470Ω` or `2.2kΩ` to tune contrast) |
| 1 | `220Ω` Resistor (1/4W) | Resistor Kit | LCD backlight current limiter |
| 1 | 830-pt Breadboard (+ 400-pt if extra space wanted) & Jumpers | HUAREW Kit | Split top rail = `3.3V`, bottom rail = `5V (VBUS)`, tie both `GND` rails together! |

---

## Visual Block & Signal Diagram

```mermaid
flowchart LR
    subgraph RAIL["Breadboard Power Rails (from Nano ESP32 USB-C)"]
        V3["3.3V Rail (from 3V3 pin)"]
        V5["5V Rail (from VBUS pin)"]
        GND["Common GND Rail"]
    end

    subgraph MCU["Arduino Nano ESP32 (3.3V Logic ONLY)"]
        K_PINS["D2..D5 (Rows 1-4)\nD6..D9 (Cols 1-4)"]
        E_PINS["D10 (CLK)\nD11 (DT)\nD12 (SW)"]
        L_PINS["A0 (RS), A1 (E)\nA3 (D4), A4 (D5)\nA5 (D6), A6 (D7)"]
    end

    subgraph INPUTS["3.3V Input Modules"]
        KP["4x4 Membrane Keypad\n(Passive Switch Matrix)"]
        ENC["KY-040 Rotary Encoder\n(+ to 3.3V, GND to GND)"]
    end

    subgraph SHIFT["2x 4-Ch Level Shifters (LV=3.3V, HV=5V)"]
        LS1["Shifter A (Ch 1-4)\nRS, E, D4, D5"]
        LS2["Shifter B (Ch 1-2)\nD6, D7"]
    end

    subgraph DISP["LCD1602 (5V Display)"]
        LCD["16x2 Parallel LCD\nVDD=5V, VSS=GND, RW=GND\nV0=10k/1k Divider\nA=5V via 220R, K=GND"]
    end

    K_PINS <--> KP
    V3 --> ENC
    E_PINS <-- "3.3V" --> ENC
    L_PINS -- "3.3V" --> LS1
    L_PINS -- "3.3V" --> LS2
    V3 --> LS1
    V3 --> LS2
    V5 --> LS1
    V5 --> LS2
    LS1 -- "5V" --> LCD
    LS2 -- "5V" --> LCD
    V5 --> LCD
```

---

## Complete Pin-by-Pin Wiring Table

### 1. Breadboard Power Rails (Wire These First!)
| Nano ESP32 Pin | Breadboard Rail | Notes |
| --- | --- | --- |
| `3V3` | Top `+` rail (**3.3V Rail**) | Powers KY-040 & Shifter `LV` pins |
| `VBUS` | Bottom `+` rail (**5V Rail**) | Supplies 5V when plugged into USB-C; powers LCD1602 & Shifter `HV` pins |
| `GND` | Top `−` rail **and** bridged to Bottom `−` rail | **Common Ground** required everywhere |

### 2. 4×4 Membrane Keypad (8 Pins — Direct 3.3V)
*Hold keypad facing you with the ribbon tail pointing down; pins are 1 to 8 from **left to right**.*

| Keypad Pin | Function | Nano ESP32 Pin | ESP32-S3 GPIO |
| --- | --- | --- | --- |
| Pin 1 (Leftmost) | Row 1 (`1 2 3 A`) | `D2` | GPIO5 |
| Pin 2 | Row 2 (`4 5 6 B`) | `D3` | GPIO6 |
| Pin 3 | Row 3 (`7 8 9 C`) | `D4` | GPIO7 |
| Pin 4 | Row 4 (`* 0 # D`) | `D5` | GPIO8 |
| Pin 5 | Col 1 (`1 4 7 *`) | `D6` | GPIO9 |
| Pin 6 | Col 2 (`2 5 8 0`) | `D7` | GPIO10 |
| Pin 7 | Col 3 (`3 6 9 #`) | `D8` | GPIO17 |
| Pin 8 (Rightmost) | Col 4 (`A B C D`) | `D9` | GPIO18 |

### 3. KY-040 Rotary Encoder (5 Pins — **3.3V Only!**)
| KY-040 Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- |
| `GND` | `GND` rail | — | — |
| `+` | **3.3V Rail** | — | **DO NOT connect to 5V** (onboard pull-ups!) |
| `CLK` | `D10` | GPIO21 | Rotation Phase A |
| `DT` | `D11` | GPIO38 | Rotation Phase B |
| `SW` | `D12` | GPIO47 | Push button (switches macro layer/mode) |

### 4. Logic Level Shifters A & B (3.3V ↔ 5V)
*Wire `LV` → 3.3V rail, `HV` → 5V rail, and both `GND` pins → `GND` rail on **both** shifters.*

| Shifter & Channel | Low Side (`LVx`) → Nano ESP32 | ESP32-S3 GPIO | High Side (`HVx`) → LCD1602 Pin |
| --- | --- | --- | --- |
| **Shifter A — Ch 1** | `LV1` → `A0` | GPIO1 | `HV1` → LCD Pin 4 (`RS`) |
| **Shifter A — Ch 2** | `LV2` → `A1` | GPIO2 | `HV2` → LCD Pin 6 (`E`) |
| **Shifter A — Ch 3** | `LV3` → `A3` *(skip `A2`!)* | GPIO4 | `HV3` → LCD Pin 11 (`D4`) |
| **Shifter A — Ch 4** | `LV4` → `A4` | GPIO11 | `HV4` → LCD Pin 12 (`D5`) |
| **Shifter B — Ch 1** | `LV1` → `A5` | GPIO12 | `HV1` → LCD Pin 13 (`D6`) |
| **Shifter B — Ch 2** | `LV2` → `A6` | GPIO13 | `HV2` → LCD Pin 14 (`D7`) |

### 5. LCD1602 Parallel Pins (All 16 Pins)
```text
LCD1602 Pin Header (Left to Right: 1 to 16)
[1:VSS] [2:VDD] [3:V0] [4:RS] [5:RW] [6:E] [7:D0] [8:D1] [9:D2] [10:D3] [11:D4] [12:D5] [13:D6] [14:D7] [15:A] [16:K]
```

| LCD Pin | Name | Connect To | Notes |
| --- | --- | --- | --- |
| 1 | `VSS` | `GND` rail | Display ground |
| 2 | `VDD` | **5V Rail (`VBUS`)** | Display 5V logic power |
| 3 | `V0` | Junction of `10kΩ` (to 5V) + `1kΩ` (to GND) | Contrast voltage ≈ `0.45V` (no pot needed!) |
| 4 | `RS` | Shifter A `HV1` | Register Select |
| 5 | `RW` | **`GND` rail** | Write-only (never drives 5V back) |
| 6 | `E` | Shifter A `HV2` | Enable |
| 7–10 | `D0`–`D3` | *Leave unconnected* | Unused in 4-bit mode |
| 11 | `D4` | Shifter A `HV3` | Data bit 4 |
| 12 | `D5` | Shifter A `HV4` | Data bit 5 |
| 13 | `D6` | Shifter B `HV1` | Data bit 6 |
| 14 | `D7` | Shifter B `HV2` | Data bit 7 |
| 15 | `A` | **5V Rail** via **`220Ω` resistor** | Backlight Anode (+), limits current to ~9 mA |
| 16 | `K` | `GND` rail | Backlight Cathode (−) |

---

## Pre-Code Verification Checklist

- [x] **3.3V GPIO safety:** Keypad is passive; KY-040 `+` is powered from `3V3`; all 6 LCD1602 signals pass through 3.3V↔5V level shifters; `RW` is tied to `GND`.
- [x] **Strapping pins avoided:** `A2` (GPIO3), `B0` (GPIO46), and `B1` (GPIO0) are completely untouched.
- [x] **Power budget:** LCD1602 logic (~2 mA) + backlight via `220Ω` (~9 mA) + KY-040 (<2 mA) ≈ 15 mA total — well within USB-C `VBUS` capacity.
- [x] **Contrast without potentiometer:** `10kΩ` (5V→V0) / `1kΩ` (V0→GND) sets `V0 ≈ 0.45V`.
- [ ] **User build check:** Double-check that top (`3.3V`) and bottom (`5V`) `+` rails are **NOT** shorted together, and that both `−` (`GND`) rails **ARE** connected together.
