# Project 06 — Playable Chrome Dino Jump Game on LCD1602 (XY Joystick + 8-Bit Buzzer)

> **Status:** Circuit Diagram Verified — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, 3.3V-only GPIOs)
> **Compatibility:** Keeps your **entire existing LCD1602 wiring untouched**! Just plug in the XY Joystick + Passive Buzzer using Male-to-Female (M2F) jumpers + one `100Ω` resistor.

---

## Controls & Gameplay Preview

* **Joystick Up (or Click `SW`):** Jump over cacti (with crisp 8-bit rising jump chirp!)
* **Joystick Down:** Duck under flying pterodactyls (custom 5×8 crouching Dino sprite!)
* **Click `SW` on Game Over:** Instant restart + live high-score tracking (`HI 0042`) + milestone fanfare every 100 pts!
* **Onboard RGB LED:** Green while running, Cyan on jump, Gold flash every 100 pts, Crimson flash on crash!

---

## Additional Parts Needed (Keep Your Existing LCD1602 Wired!)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 1 | XY Joystick Module (`KY-023`) | ELEGOO 37-in-1 | **MUST be powered from Nano `3.3V` pin (NOT 5V rail!)** |
| 1 | KY-006 Passive Buzzer Module | ELEGOO 37-in-1 | Retro 8-bit jump, score & game-over sound effects |
| 1 | `100Ω` Resistor (1/4W) | Resistor Kit | Protects `D5` GPIO from buzzer coil current (~12 mA avg) |
| 7 | Male-to-Female (M2F) Jumper Wires | HUAREW Kit | 5 for Joystick + 2 for Buzzer |

---

## Visual Wiring Diagram (Adds Directly to Your Existing Breadboard!)

```mermaid
flowchart LR
    subgraph EXISTING["Already Wired — DO NOT TOUCH!"]
        LCD["LCD1602 (Pins A0, A1, A3, A4, A5, A6)\nTop Red + Rail = 5V (VBUS)\nTop Blue - Rail = GND"]
    end

    subgraph MCU["Arduino Nano ESP32 (Free Bottom Pins + 3.3V)"]
        P3V["3.3V Pin (Top-Right, next to D13)"]
        PD2["D2 (GPIO5 / ADC1_CH4)"]
        PD3["D3 (GPIO6 / ADC1_CH5)"]
        PD4["D4 (GPIO7 / SW)"]
        PD5["D5 (GPIO8 / Tone PWM)"]
    end

    subgraph JOY["XY Joystick Module (3.3V ONLY!)"]
        J["+5V -> Nano 3.3V Pin!\nGND -> Blue - Rail\nVRx -> D2\nVRy -> D3\nSW  -> D4"]
    end

    subgraph SFX["KY-006 Passive Buzzer"]
        R1["100Ω Resistor"]
        BZ["S (Signal) <- 100Ω <- D5\nMid -> Unconnected\n- (GND) -> Blue - Rail"]
    end

    GND["Blue - Rail (Common GND)"]

    P3V -- "3.3V ONLY!" --> J
    J --> GND
    J -- "VRx (0-3.3V)" --> PD2
    J -- "VRy (0-3.3V)" --> PD3
    J -- "SW (3.3V)" --> PD4

    PD5 --> R1 --> BZ --> GND
```

---

## Exact Pin-by-Pin Wiring Table (Only the New Parts!)

### 1. XY Joystick Module (5 M2F Wires — **3.3V ONLY!**)
| Joystick Pin Label | Connect To | ESP32-S3 GPIO | Critical Notes |
| --- | --- | --- | --- |
| `GND` | Breadboard **Blue `−` rail (`GND`)** | — | Common ground |
| `+5V` *(or `VCC`)* | Nano ESP32 **`3.3V` pin** *(top-right, between `B0` and `D13`)* | — | **CRITICAL: DO NOT plug into the Red `5V` rail!** Powering at `3.3V` keeps analog outputs strictly `0–3.3V` safe! |
| `VRx` | Nano **`D2`** *(bottom row)* | GPIO5 (`ADC1_CH4`) | X-axis analog input |
| `VRy` | Nano **`D3`** *(bottom row)* | GPIO6 (`ADC1_CH5`) | Y-axis analog input (Up = Jump, Down = Duck) |
| `SW` | Nano **`D4`** *(bottom row)* | GPIO7 | Joystick press-down click (Start / Restart / Jump) |

### 2. KY-006 Passive Buzzer (2 M2F Wires + 1× `100Ω` Resistor)
*Check the markings on the KY-006 PCB: one outer pin is **`S`** (Signal) and the opposite outer pin is **`-`** (GND); the middle pin is unused.*

| Buzzer Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- |
| `S` (Signal) | Nano **`D5`** *(bottom row)* **through a `100Ω` resistor** | GPIO8 | Put `100Ω` resistor on an empty breadboard column between `D5` wire and buzzer `S` wire |
| Middle pin | *Leave empty* | — | Not connected |
| `-` (GND) | Breadboard **Blue `−` rail (`GND`)** | — | Common ground |

*(Tip: How to wire the `100Ω` resistor in series cleanly on your breadboard: plug one leg into empty column **30**, row `e`, and the other leg into empty column **35**, row `e`. Plug a wire from Nano `D5` into col **30**, row `d`, and the M2F wire from Buzzer `S` into col **35**, row `d`!)*

---

## Pre-Code Hardware Verification Checklist

- [x] **3.3V GPIO safety:** Joystick `+5V` pin is powered strictly from Nano **`3.3V`** (so `VRx`/`VRy` never exceed 3.3V); `SW` uses internal `INPUT_PULLUP`.
- [x] **ADC1 verified:** `D2` (`ADC1_CH4`) and `D3` (`ADC1_CH5`) are native ESP32-S3 **ADC1** pins (immune to Wi-Fi ADC2 conflicts).
- [x] **Buzzer GPIO protection:** `100Ω` series resistor limits `D5` average tone current to ~12 mA regardless of whether KY-006 is piezo or magnetic.
- [x] **Zero conflict with existing LCD1602:** LCD stays untouched on `A0, A1, A3, A4, A5, A6`; Joystick + Buzzer use `D2–D5` + `3.3V`.
- [x] **Strapping pins avoided:** `A2` (GPIO3), `B0` (GPIO46), `B1` (GPIO0) remain untouched.
- [ ] **User build check:** Double-check the Joystick's `+5V` wire goes to Nano **`3.3V`** (NOT the Red `5V` rail!), and confirm the `100Ω` resistor is in series with Buzzer `S`.
