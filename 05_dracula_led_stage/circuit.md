# Project 05 — 8-LED Beat-Synced Concert Stage (Add-On for Dracula LCD or Standalone)

> **Status:** Circuit Diagram Verified — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, 3.3V-only GPIOs, PWM on all `D2–D9`)
> **Compatibility:** Drops straight into the empty middle space (cols 20–45) of your existing `04_lcd_lyric_animator` breadboard without moving a single LCD wire—or runs standalone!

---

## LED Polarity & Safety Quick Rules

```text
   5mm LED Polarity:
       ___
      /   \
     |     |
     |_____| <-- Flat edge on rim = Cathode (-) -> GND
      |   |
      |   +--- Short leg = Cathode (-) -> GND
      +------- Long leg  = Anode (+)   <- Resistor <- Nano GPIO (D2..D9)
```

* **Always use a series resistor** on every LED (never plug a bare LED straight across 3.3V/5V or a GPIO pin!).
* **Resistor values for 3.3V Nano ESP32 GPIOs:**
  * **Red / Yellow / Green LEDs** ($V_f \approx 2.0\text{V}$): **`220Ω`** → ~`5.9 mA` (bright & safe)
  * **Blue / White LEDs** ($V_f \approx 3.0\text{V}$): **`100Ω`** → ~`3.0 mA` (matches brightness cleanly; `220Ω` also works, just dimmer)
* **For big clusters (10–30 LEDs on 1 channel):** Use an `S8050` or `2N2222` NPN transistor low-side switch from `5V (VBUS)` with a `1kΩ` base resistor instead of driving them straight from a single GPIO.

---

## Bill of Materials (From Your Kits)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 8 | 5mm LEDs (Symmetrical stage: `2× Red, 2× Blue, 2× White, 2× Yellow` — or any 8 colors!) | DiCUNO LED Kit | Arranged symmetrically left-to-right |
| 4 | `220Ω` Resistors (1/4W) | Resistor Kit | For the 2 Red + 2 Yellow LEDs |
| 4 | `100Ω` Resistors (1/4W) | Resistor Kit | For the 2 Blue + 2 White LEDs |
| 9 | Jumper Wires | HUAREW Kit | 8 signal wires (`D2–D9`) + 1 `GND` bridge to bottom `−` rail |

---

## Visual Wiring Diagram (Drops Right Into Empty Middle of Your Breadboard!)

```mermaid
flowchart LR
    subgraph MCU["Arduino Nano ESP32 (Bottom Header — 100% Free!)"]
        G["Bottom GND Pin"]
        P2["D2 (GPIO5)"]
        P3["D3 (GPIO6)"]
        P4["D4 (GPIO7)"]
        P5["D5 (GPIO8)"]
        P6["D6 (GPIO9)"]
        P7["D7 (GPIO10)"]
        P8["D8 (GPIO17)"]
        P9["D9 (GPIO18)"]
    end

    subgraph LEDS["8-LED Symmetrical Concert Bar (Cols 22..43)"]
        L1["220Ω -> Red LED 1"]
        L2["100Ω -> Blue LED 2"]
        L3["100Ω -> White LED 3"]
        L4["220Ω -> Yellow LED 4"]
        L5["220Ω -> Yellow LED 5"]
        L6["100Ω -> White LED 6"]
        L7["100Ω -> Blue LED 7"]
        L8["220Ω -> Red LED 8"]
    end

    RAIL["Bottom Blue - Rail (Common GND)"]

    G --> RAIL
    P2 --> L1 --> RAIL
    P3 --> L2 --> RAIL
    P4 --> L3 --> RAIL
    P5 --> L4 --> RAIL
    P6 --> L5 --> RAIL
    P7 --> L6 --> RAIL
    P8 --> L7 --> RAIL
    P9 --> L8 --> RAIL
```

---

## Pin-by-Pin Wiring Table

### 1. Ground Rail Bridge (1 Wire)
| From | To | Notes |
| --- | --- | --- |
| Nano ESP32 **Bottom `GND`** *(next to `RST` / `D2`)* | Breadboard **Bottom Blue `−` rail** | Ties all 8 LED cathodes to common ground |

### 2. Symmetrical 8-LED Stage Array (`D2`–`D9`)
*Plug each LED's **short leg (−)** straight into the **Bottom Blue `−` rail**, and its **long leg (+)** into row `a`–`e`. Connect the resistor from that same column to a jumper wire going to the Nano ESP32 pin:*

| LED # | Color | Nano ESP32 Pin | ESP32-S3 GPIO | Series Resistor | Role in *Dracula* Show |
| --- | --- | --- | --- | --- | --- |
| 1 (Far Left) | Red | `D2` | GPIO5 | `220Ω` | Crimson `DRACULA` drop / outer VU |
| 2 | Blue | `D3` | GPIO6 | `100Ω` | `turning BLUE` burst / scanner |
| 3 | White | `D4` | GPIO7 | `100Ω` | `STAR` paparazzi strobe / lightning |
| 4 (Center-L) | Yellow | `D5` | GPIO8 | `220Ω` | `DAYLIGHT` sunrise / center beat |
| 5 (Center-R) | Yellow | `D6` | GPIO9 | `220Ω` | `DAYLIGHT` sunrise / center beat |
| 6 | White | `D7` | GPIO10 | `100Ω` | `STAR` paparazzi strobe / lightning |
| 7 | Blue | `D8` | GPIO17 | `100Ω` | `turning BLUE` burst / scanner |
| 8 (Far Right) | Red | `D9` | GPIO18 | `220Ω` | Crimson `DRACULA` drop / outer VU |

---

## Pre-Code Hardware Verification Checklist

- [x] **3.3V GPIO safety:** Every LED is driven at 3.3V through an individual current-limiting resistor (`220Ω` for Red/Yellow ≈ 5.9 mA; `100Ω` for Blue/White ≈ 3.0 mA).
- [x] **Total current budget:** Maximum simultaneous draw with all 8 LEDs at 100% brightness ≈ **36 mA** (well inside ESP32-S3 limits).
- [x] **Zero pin conflict with LCD1602:** LCD uses `A0, A1, A3, A4, A5, A6` (top header); LEDs use `D2–D9` (bottom header).
- [x] **Strapping pins avoided:** `D2–D9` (`GPIO5–10, 17–18`) are all clean non-strapping PWM-capable GPIOs.
- [x] **Common ground:** Bottom Blue `−` rail wired directly to Nano ESP32 `GND`.
- [ ] **User build check:** Confirm every LED's **short leg / flat rim (−)** is in the **Bottom Blue `−` rail**, and every LED has its own resistor in series.
