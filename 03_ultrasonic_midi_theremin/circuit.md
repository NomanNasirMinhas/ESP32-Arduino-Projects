# Project 03 — Ultrasonic + Light Air Theremin (Buzzer & USB-MIDI)

> **Status:** Circuit Diagram Ready — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, native USB-MIDI + PWM audio, 3.3V logic)
> **Power:** Single USB-C cable (`3V3` powers LDR, button, LEDs, LV shifter side; `VBUS` 5V powers HC-SR04, buzzer driver, and HV shifter side).

---

## Bill of Materials (From Your Kits)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 1 | Arduino Nano ESP32 (with headers) | Nano ESP32 | Plays buzzer & sends native USB-MIDI |
| 1 | HC-SR04 Ultrasonic Distance Sensor | ELEGOO 37-in-1 | Right hand controls **pitch** (5V module!) |
| 1 | KY-018 Photo-Resistor (LDR) Module | ELEGOO 37-in-1 | Left hand controls **vibrato / mute / modulation** (3.3V) |
| 1 | KY-006 Passive Buzzer Module | ELEGOO 37-in-1 | Standalone audio output (driven via NPN transistor) |
| 1 | KY-004 Tactile Button Module | ELEGOO 37-in-1 | Cycles musical scales & toggles Buzzer/USB-MIDI |
| 1 | 4-Ch Bi-Directional Logic Level Converter | 5-Pack Shifters | **CRITICAL:** shifts HC-SR04 5V `ECHO` down to 3.3V! |
| 1 | `S8050` or `2N2222` NPN Transistor (TO-92) | BOJACK Transistor Kit | Protects GPIO7 from magnetic/piezo buzzer load |
| 2 | `1kΩ` Resistors (1/4W) | Resistor Kit | 1× transistor base, 1× parallel discharge across buzzer |
| 3 | `100Ω` Resistors (1/4W) | Resistor Kit | 1× buzzer series limiter, 2× Blue & White LEDs |
| 3 | `220Ω` Resistors (1/4W) | Resistor Kit | Red, Yellow, Green LEDs |
| 5 | 5mm LEDs (Red, Yellow, Green, Blue, White) | DiCUNO LED Kit | 5-step visual pitch / octave meter |
| 1 | 830-pt Breadboard & Jumpers | HUAREW Kit | Space HC-SR04 & LDR ~10 cm apart for two-hand play |

---

## Visual Block & Safety Diagram

```mermaid
flowchart LR
    subgraph PWR["Power Rails (USB-C)"]
        V3["3.3V Rail (3V3)"]
        V5["5V Rail (VBUS)"]
        GND["Common GND"]
    end

    subgraph MCU["Arduino Nano ESP32 (3.3V Logic)"]
        US_P["D2 (TRIG)\nD3 (ECHO)"]
        LDR_P["A0 (LDR Analog)"]
        BUZ_P["D4 (Audio PWM)"]
        BTN_P["D5 (Scale/Mode)"]
        LED_P["D6..D10 (5x Pitch LEDs)"]
    end

    subgraph SHIFTER["4-Ch Level Shifter (LV=3.3V, HV=5V)"]
        LS["Ch1: TRIG (3.3V->5V)\nCh2: ECHO (5V->3.3V)"]
    end

    subgraph SENS["Sensors (Two-Hand Control)"]
        HCSR["HC-SR04 Ultrasonic\n(VCC=5V, GND=GND)"]
        LDR["KY-018 LDR Module\n(+ to 3.3V, - to GND)"]
        BTN["KY-004 Button\n(+ to 3.3V, - to GND)"]
    end

    subgraph AUDIO["NPN Buzzer Driver Stage (5V)"]
        Q1["2N2222 / S8050\n(Base via 1kR)"]
        BUZ["KY-006 Passive Buzzer\n(5V via 100R, 1kR across pins)"]
    end

    subgraph VIZ["5-LED Pitch Meter"]
        BAR["Red/Yel/Grn (220R)\nBlu/Wht (100R) -> GND"]
    end

    US_P <-- "3.3V" --> LS
    V3 --> LS
    V5 --> LS
    LS <-- "5V" --> HCSR
    V5 --> HCSR

    V3 --> LDR
    LDR -- "S (0-3.3V)" --> LDR_P
    V3 --> BTN
    BTN -- "S (3.3V)" --> BTN_P

    BUZ_P --> Q1
    V5 --> BUZ --> Q1
    Q1 -- "Emitter" --> GND

    LED_P --> BAR
```

### NPN Passive Buzzer Driver (Works with BOTH Piezo & Magnetic KY-006)
```text
   5V (VBUS) ---[ 100Ω ]---+--- KY-006 "S" pin
                           |
                        [ 1kΩ ]  (parallel discharge path for piezo elements)
                           |
   Collector (C, right) ---+--- KY-006 "-" pin
   Base      (B, middle) <--- [ 1kΩ ] <--- Nano ESP32 D4 (GPIO7)
   Emitter   (E, left)   ---> GND
   (Leave KY-006 middle pin unconnected; hold S8050/2N2222 flat side toward you = E-B-C)
```

---

## Complete Pin-by-Pin Wiring Table

### 1. Breadboard Power Rails
| Nano ESP32 Pin | Breadboard Rail | Notes |
| --- | --- | --- |
| `3V3` | Top `+` rail (**3.3V Rail**) | Powers LDR, Button, Shifter `LV` |
| `VBUS` | Bottom `+` rail (**5V Rail**) | Powers HC-SR04, Buzzer stage, Shifter `HV` |
| `GND` | Both `−` rails tied together | Common ground |

### 2. HC-SR04 Ultrasonic via Logic Level Shifter (CRITICAL!)
| Level Shifter Pin | Connects To | Notes |
| --- | --- | --- |
| `LV` | **3.3V Rail** | Low-voltage reference |
| `HV` | **5V Rail (`VBUS`)** | High-voltage reference |
| `GND` (both sides) | `GND` rail | Common ground |
| `LV1` ↔ `HV1` | Nano `D2` (GPIO5) ↔ HC-SR04 `TRIG` | Shifts 3.3V trigger up to 5V |
| `LV2` ↔ `HV2` | Nano `D3` (GPIO6) ↔ HC-SR04 `ECHO` | **Protects GPIO6 from 5V ECHO pulse!** |

*Also connect HC-SR04 `VCC` → **5V Rail (`VBUS`)** and HC-SR04 `GND` → `GND` rail.*

### 3. KY-018 Photo-Resistor (LDR) & KY-004 Mode Button (3.3V)
| Module | Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- | --- |
| KY-018 LDR | `-` | `GND` rail | — | — |
| KY-018 LDR | Middle (`+`) | **3.3V Rail** | — | Keeps analog output strictly `0–3.3V` |
| KY-018 LDR | `S` | `A0` | GPIO1 (`ADC1_CH0`) | Hand shadow modulates vibrato/volume |
| KY-004 Button | `-` / `+` / `S` | `GND` / **3.3V Rail** / `D5` | GPIO8 | Cycles scales & Buzzer/USB-MIDI mode |

### 4. Passive Buzzer Driver (KY-006 + NPN Transistor)
| Connection | From | Through | To |
| --- | --- | --- | --- |
| Base drive | Nano `D4` (GPIO7) | `1kΩ` resistor | NPN **Base (middle pin)** |
| Emitter | NPN **Emitter (left pin)** | Direct wire | `GND` rail |
| Buzzer supply | **5V Rail (`VBUS`)** | `100Ω` resistor | KY-006 `S` pin |
| Buzzer return | KY-006 `-` pin | Direct wire | NPN **Collector (right pin)** |
| Parallel bleed | KY-006 `S` pin | `1kΩ` resistor | KY-006 `-` pin |

### 5. 5-LED Pitch Visualizer Bar
| LED Position & Color | Nano ESP32 Pin | ESP32-S3 GPIO | Series Resistor | Cathode (−) |
| --- | --- | --- | --- | --- |
| LED 1 — Red (Low) | `D6` | GPIO9 | `220Ω` | `GND` |
| LED 2 — Yellow | `D7` | GPIO10 | `220Ω` | `GND` |
| LED 3 — Green (Mid) | `D8` | GPIO17 | `220Ω` | `GND` |
| LED 4 — Blue | `D9` | GPIO18 | `100Ω` | `GND` |
| LED 5 — White (High) | `D10` | GPIO21 | `100Ω` | `GND` |

---

## Pre-Code Verification Checklist

- [x] **3.3V GPIO safety:** HC-SR04 `ECHO` (5V) is safely level-shifted to 3.3V before hitting `D3`; KY-018 LDR and KY-004 button are powered strictly from `3V3`.
- [x] **Buzzer GPIO protection:** Driven via `S8050`/`2N2222` NPN transistor + `1kΩ` base resistor + `100Ω` current limiter, protecting GPIO7 regardless of whether the KY-006 element is piezo or magnetic.
- [x] **LED current safety:** Red/Yellow/Green at `220Ω` (~6 mA each); Blue/White at `100Ω` (~3 mA each) — total < 25 mA.
- [x] **Strapping pins avoided:** Only `D2–D10` and `A0` used.
- [ ] **User build check:** Confirm HC-SR04 `ECHO` goes to the **HV** side of the level shifter (never directly to `D3`!), and space the ultrasonic sensor & LDR slightly apart on the breadboard for comfortable two-hand playing.
