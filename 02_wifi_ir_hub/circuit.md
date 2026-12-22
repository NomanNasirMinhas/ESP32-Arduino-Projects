# Project 02 — Wi-Fi-to-IR Smart Remote Hub (Transistor IR Blaster)

> **Status:** Circuit Diagram Ready — **Awaiting hardware build & go-ahead before coding**
> **Board:** Arduino Nano ESP32 (`ABX00083`, Wi-Fi web dashboard, 3.3V logic)
> **Power:** Single USB-C cable (`3V3` powers sensors/logic; `VBUS` 5V powers the transistor-boosted IR emitter).

---

## Bill of Materials (From Your Kits)

| Qty | Component | Source Kit | Notes |
| --- | --- | --- | --- |
| 1 | Arduino Nano ESP32 (with headers) | Nano ESP32 | Hosts mobile web UI & IR TX/RX |
| 1 | KY-022 IR Receiver Module (VS1838B) | ELEGOO 37-in-1 | Clones any TV/AC/fan remote (3.3V safe) |
| 1 | KY-005 IR Emission Module | ELEGOO 37-in-1 | 940nm IR LED transmitter |
| 1 | KY-004 Tactile Button Module | ELEGOO 37-in-1 | Physical "Learn Remote Code" button |
| 1 | `S8050` or `2N2222` NPN Transistor (TO-92) | BOJACK Transistor Kit | Low-side high-current IR LED driver |
| 1 | `1kΩ` Resistor (1/4W) | Resistor Kit | Transistor base current limiter (`2.6 mA`) |
| 1 | `100Ω` Resistor (1/4W) | Resistor Kit | IR LED series limiter (`~36 mA` safe continuous; optional: two `100Ω` in parallel = `50Ω` for longer range) |
| 2 | `220Ω` Resistors (1/4W) | Resistor Kit | Status LED current limiters |
| 2 | 5mm LEDs (1× Green, 1× Red) | DiCUNO LED Kit | Green = Wi-Fi/RX ready, Red = IR transmitting |
| 1 | 400-pt or 830-pt Breadboard & Jumpers | HUAREW Kit | Clean compact build |

---

## Visual Block & Transistor Driver Diagram

```mermaid
flowchart LR
    subgraph PWR["Power Rails (USB-C)"]
        V3["3.3V Rail (3V3)"]
        V5["5V Rail (VBUS)"]
        GND["Common GND"]
    end

    subgraph MCU["Arduino Nano ESP32 (3.3V Logic)"]
        P_RX["D2 (IR Receive)"]
        P_TX["D3 (38kHz IR TX)"]
        P_GRN["D4 (Green LED)"]
        P_RED["D5 (Red LED)"]
        P_BTN["D6 (Learn Button)"]
    end

    subgraph SENS["3.3V Inputs"]
        IR_RX["KY-022 IR Receiver\n(+ to 3.3V, - to GND)"]
        BTN["KY-004 Button\n(+ to 3.3V, - to GND)"]
    end

    subgraph DRIVER["NPN High-Power IR Blaster (5V Stage)"]
        RB["1kR Base Resistor"]
        Q1["NPN Transistor\n2N2222 / S8050\n(Flat face: E-B-C)"]
        RIR["100R Resistor"]
        IR_TX["KY-005 IR LED\n(S=Anode, -=Cathode)"]
    end

    subgraph LEDS["Status LEDs"]
        L1["220R -> Green LED -> GND"]
        L2["220R -> Red LED -> GND"]
    end

    V3 --> IR_RX
    IR_RX -- "S (3.3V)" --> P_RX
    V3 --> BTN
    BTN -- "S (3.3V)" --> P_BTN

    P_TX --> RB --> Q1
    V5 --> RIR --> IR_TX --> Q1
    Q1 -- "Emitter" --> GND

    P_GRN --> L1
    P_RED --> L2
```

### NPN Transistor (`S8050` / `2N2222`) Schematic & Pinout Check
```text
   Flat side facing YOU, pins pointing DOWN (Left -> Right = E - B - C):

         _______
        | S8050 |  (or 2N2222)
        |_______|
         |  |  |
         E  B  C
         |  |  |
         |  |  +--- Collector (C) <--- KY-005 "-" pin (Cathode)
         |  |                            ^
         |  |                          KY-005 "S" pin (Anode) <--- [100Ω] <--- 5V (VBUS)
         |  |
         |  +------ Base (B)      <--- [1kΩ] <--- Nano ESP32 D3 (GPIO6)
         |
         +--------- Emitter (E)   ---> GND
```

---

## Complete Pin-by-Pin Wiring Table

### 1. Breadboard Power Rails
| Nano ESP32 Pin | Breadboard Rail | Notes |
| --- | --- | --- |
| `3V3` | Top `+` rail (**3.3V Rail**) | Powers KY-022 IR Receiver & KY-004 Button |
| `VBUS` | Bottom `+` rail (**5V Rail**) | Powers IR Blaster LED stage ONLY |
| `GND` | Both `−` rails tied together | Common ground |

### 2. KY-022 IR Receiver (3 Pins — Direct 3.3V)
| KY-022 Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- |
| `-` (GND) | `GND` rail | — | — |
| Middle (`+` / VCC) | **3.3V Rail** | — | VS1838B runs cleanly on 2.7V–5.5V |
| `S` (Signal) | `D2` | GPIO5 | Active-LOW 38kHz demodulated output |

### 3. Transistor-Boosted KY-005 IR Blaster
| Connection | From | Through | To | Notes |
| --- | --- | --- | --- | --- |
| Base drive | Nano ESP32 `D3` (GPIO6) | `1kΩ` resistor | NPN **Base (middle pin)** | Limits GPIO draw to ~2.6 mA |
| Emitter | NPN **Emitter (left pin)** | Direct wire | `GND` rail | Low-side switch ground |
| IR LED power | **5V Rail (`VBUS`)** | `100Ω` resistor | KY-005 `S` pin (Anode) | Peak ~36 mA (safe even if stuck ON) |
| IR LED sink | KY-005 `-` pin (Cathode) | Direct wire | NPN **Collector (right pin)** | Leave KY-005 middle pin unconnected |

### 4. Status LEDs & Learn Button
| Component | Pin | Connect To | ESP32-S3 GPIO | Notes |
| --- | --- | --- | --- | --- |
| Green LED | Anode (+ long leg) | `D4` via **`220Ω`** | GPIO7 | Wi-Fi connected / RX blink |
| Green LED | Cathode (− short leg/flat) | `GND` rail | — | — |
| Red LED | Anode (+ long leg) | `D5` via **`220Ω`** | GPIO8 | Blinks on IR transmit |
| Red LED | Cathode (− short leg/flat) | `GND` rail | — | — |
| KY-004 Button | `-` / `+` / `S` | `GND` / **3.3V Rail** / `D6` | GPIO9 | Press to enter "Learn" mode |

---

## Pre-Code Verification Checklist

- [x] **3.3V GPIO safety:** KY-022 and KY-004 run at `3V3`; transistor base is driven via `1kΩ` so 5V never reaches `D3`.
- [x] **No level shifters needed:** Pure 3.3V inputs + NPN low-side transistor switch cleanly bridges 3.3V control to 5V IR LED load.
- [x] **Thermal & current safety:** Even if `D3` stayed stuck HIGH, IR LED current is capped at `(5V - 1.2V - 0.2V) / 100Ω = 36 mA`, dissipating `0.13W` (< `0.25W` resistor rating).
- [x] **Strapping pins avoided:** Only `D2–D6` used.
- [ ] **User build check:** Confirm flat side of `S8050`/`2N2222` faces you for `E-B-C` (left-to-right), and verify LED polarity (long leg = `+`).
