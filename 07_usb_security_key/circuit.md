# Project 07 — USB security key prototype

**Built and flashed.** Windows enumerated the FIDO interface and the Nano recorded a button press. See the [local test guide](./README.md) for PIN setup and verification.

One ELEGOO button confirms physical presence for a USB authentication request. The Arduino Nano ESP32 (ABX00083) already has a status LED and a native USB-C port. The button alone cannot verify identity or unlock Windows.

## Wiring diagram

**Unplug USB and any other power before wiring.** Use the Nano on its own, clear of any previous 5 V breadboard wiring. Hold it component side up with USB-C at the top. Follow the button's printed `S` and `−` markings even if its header faces the other way.

![Three jumpers connect the Nano to the ELEGOO button. D6 goes to S, 3V3 goes to the center pin and GND goes to minus.](./wiring.png)

[Open the scalable wiring diagram](./wiring.svg)

## Parts

| Quantity | Part | Details |
| --- | --- | --- |
| 1 | Arduino Nano ESP32 with headers | ABX00083, 3.3 V GPIO |
| 1 | ELEGOO three-pin Button Switch module | Normally open push-button with a built-in 10 kΩ resistor between the center pin and `S` |
| 3 | Jumper wires | Female-to-female for direct header connections, or male-to-female if the Nano is on a breadboard |
| 1 | USB data cable | USB-C at the Nano, carries both data and power |

## Wiring table and pin map

| Wire | Nano label | ESP32-S3 | Button pin | Function |
| --- | --- | --- | --- | --- |
| Black | `GND` between `D2` and `RST` | Ground | `−` | Common ground |
| Red | `3V3` between `D13` and `B0` | Regulated 3.3 V | Center, sometimes marked `+` | Powers the built-in pull-up |
| Blue | `D6` between `D7` and `D5` | GPIO9 | `S` | Digital input, low when pressed |

Only these three jumpers are needed. **Use the header marked D6.** GPIO6 is a different pin, labeled D3.

### Electrical schematic

```text
 Nano ESP32          ELEGOO Button Switch module

 3V3 ─────── center ─────[ 10 kΩ ]────┐
                                      │
 D6  ────────── S ────────────────────●────o/ o──── − ─── Nano GND
 (GPIO9)                                 push to close
```

The pull-up holds D6 near 3.3 V when released. Pressing the button connects D6 to ground, bringing it near 0 V. Keep D6 configured as an input. The switch directly grounds the signal when pressed.

## Hardware checks

- [x] **Voltage and ground.** USB powers the Nano. The button shares Nano ground and sees only 3.3 V. Leave `VBUS`, `VIN` and external power rails disconnected. No level converter is needed.
- [x] **Current.** The closed switch draws about 3.3 V / 10 kΩ = 0.33 mA through the pull-up. D6 senses the signal. No external LED or high-current load is connected.
- [x] **Pin selection.** GPIO9 is clear of the ESP32-S3 strapping pins GPIO0, GPIO3, GPIO45 and GPIO46. Keep external wiring off `B0`, `B1` and `A2`. USB D− and D+ are already routed to GPIO19 and GPIO20.
- [x] **Status LED.** The onboard RGB LED has a 499 Ω series resistor per channel. Its active-low channels use GPIO46, GPIO0 and GPIO45. Use the onboard connections only, after boot.

The [Arduino pinout](https://docs.arduino.cc/resources/pinouts/ABX00083-full-pinout.pdf), [board schematic](https://docs.arduino.cc/resources/schematics/ABX00083-schematics.pdf) and [Espressif boot pin guide](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html#strapping-pins) document these connections.

## Checks when rebuilding

- [ ] Confirm the module matches the [ELEGOO Button Switch, lesson 6, page 84](https://spot.pcc.edu/~dgoldman/labs/37SENSORKIT.pdf#page=84). If unsure, use a meter with the module disconnected. Expect about 10 kΩ between center and `S`, and an open circuit between `S` and `−` that closes only when pressed. If the readings differ, check the module variant before powering it.
- [ ] Trace the three jumpers by pin name. Confirm the center wire ends at `3V3` and the ground wire ends at `GND`, clear of `RST`.
- [ ] Connect the USB data cable after checking the wiring. A brief cyan light when pressing the idle button confirms the input works.

## Windows software

| Goal | What is needed |
| --- | --- |
| Assemble the circuit | No software or Windows settings changes. |
| Test a website sign-in | Use a WebAuthn browser such as Edge on Windows 10 version 1903 or later, or Windows 11. Windows provides [WebAuthn support for USB keys](https://learn.microsoft.com/en-us/windows/security/identity-protection/hello-for-business/webauthn-apis). No separate FIDO driver or companion app is normally needed. Use a disposable test account. |
| Unlock this PC | The PC reported no Microsoft Entra join or domain join. [Microsoft's built-in FIDO2 Windows sign-in](https://learn.microsoft.com/en-us/entra/identity/authentication/howto-authentication-passwordless-security-key-windows) requires a configured Entra-joined or hybrid-joined device. A standalone PC would need additional Windows software compatible with the account and key. |

A custom [Windows Credential Provider](https://learn.microsoft.com/en-us/windows/win32/secauthn/credential-providers-in-windows) can present a sign-in tile. Windows still needs an authentication mechanism that accepts the credential. Test any such integration in a VM and keep a working built-in sign-in method. Treat this board as an experimental authenticator and keep real recovery credentials separate.
