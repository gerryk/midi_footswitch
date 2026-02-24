# MIDI Footswitch - Circuit Schematic

## Bill of Materials

| Ref  | Component                    | Value      | Notes                                    |
|------|------------------------------|------------|------------------------------------------|
| U1   | Seeed XIAO ESP32-C3         | -          | MCU board                                |
| SW1  | Momentary footswitch (SPST) | N/O        | Normally open, e.g. generic guitar pedal |
| LED1 | RGB LED common cathode       | -          | 5mm or 3mm diffused                      |
| R1   | Resistor                     | 220 ohm    | Red LED current limit                    |
| R2   | Resistor                     | 150 ohm    | Green LED current limit                  |
| R3   | Resistor                     | 100 ohm    | Blue LED current limit                   |
| R4   | Resistor                     | 33 ohm     | MIDI TX series resistor (pin 5)          |
| R5   | Resistor                     | 10 ohm     | MIDI TX series resistor (pin 4, via 3.3V)|
| J1   | 5-pin DIN socket             | MIDI OUT   | Female, panel-mount                      |

> **LED resistor note:** Values above assume a common-cathode RGB LED with
> typical forward voltages of ~2.0V (red), ~3.0V (green), ~3.0V (blue)
> driven from 3.3V GPIO at ~5-6mA per channel. Adjust to taste/brightness.
> If using a common-anode LED, connect the anode to 3.3V and invert
> the PWM logic in firmware (255 = off, 0 = full on).

## Pin Assignments

| XIAO Pin | GPIO  | Function          | Connects To         |
|----------|-------|-------------------|----------------------|
| D1       | GPIO3 | Footswitch input  | SW1 (other leg: GND) |
| D3       | GPIO5 | LED Red (PWM)     | R1 -> LED1 Red anode |
| D4       | GPIO6 | LED Green (PWM)   | R2 -> LED1 Green anode |
| D5       | GPIO7 | LED Blue (PWM)    | R3 -> LED1 Blue anode |
| D6       | GPIO21| MIDI TX (Serial1) | R4 -> DIN pin 5      |
| 3V3      | -     | 3.3V power        | R5 -> DIN pin 4      |
| GND      | -     | Ground            | SW1, LED1 cathode    |

## Circuit Schematic (ASCII)

```
                        XIAO ESP32-C3
                    +-------------------+
                    |                   |
                    |  D1 (GPIO3) o-----+------ SW1 ------o GND
                    |                   |      (N/O footswitch)
                    |                   |
                    |  D3 (GPIO5) o-----+--[R1 220R]--+
                    |                   |              |
                    |  D4 (GPIO6) o-----+--[R2 150R]--+--- RGB LED (common cathode)
                    |                   |              |       |
                    |  D5 (GPIO7) o-----+--[R3 100R]--+       |
                    |                   |                     |
                    |             GND o-----------------------+
                    |                   |
                    |                   |
                    |  D6 (GPIO21) o----+--[R4 33R]----> DIN Pin 5 (MIDI data)
                    |                   |
                    |          3V3 o----+--[R5 10R]----> DIN Pin 4 (MIDI +V)
                    |                   |
                    |          GND o---------+--------> DIN Pin 2 (MIDI shield/GND)
                    |                   |
                    +-------------------+


       5-Pin DIN (MIDI OUT) - viewed from solder side:

              4   5
            .-------.
           /    2    \
          |  1     3  |
           \_________/

        Pin 1: NC (not connected)
        Pin 2: GND / Shield
        Pin 3: NC (not connected)
        Pin 4: +V via R5 from 3.3V
        Pin 5: MIDI data via R4 from TX

       NOTE: MIDI spec calls for 5V on pin 4 with a 220 ohm resistor
       from +5V. Since the XIAO runs at 3.3V, we use lower series
       resistors (33R on data, 10R on +V) to maintain adequate current
       for the optocoupler on the receiving device (~5mA). Most modern
       MIDI receivers work fine with 3.3V signalling. If you encounter
       compatibility issues, power the MIDI output circuit from 5V (the
       XIAO's USB 5V pin) with standard 220R resistors instead:

       Alternative (5V MIDI, better compatibility):
         XIAO 5V  o--[220R]---> DIN Pin 4
         D6 (TX)  o--[220R]---> DIN Pin 5
```

## MIDI Output Detail (3.3V direct drive)

The MIDI spec expects ~5mA through the receiving optocoupler. With 3.3V
logic and typical optocoupler Vf of ~1.2V:

- Available voltage: 3.3V - 1.2V = 2.1V
- Target current: 5mA
- Total series resistance: 2.1V / 5mA = 420 ohm
- Split between R4 (33R) and R5 (10R) = 43 ohm total in the loop
  when data line is LOW (current flows pin4 -> opto -> pin5 -> GND via TX)

> If this doesn't reliably drive all receivers, switch to the 5V
> alternative described above with 220R resistors.

## Alternative: 3.5mm TRS MIDI (Type A)

If you prefer a 3.5mm TRS jack instead of 5-pin DIN (common on modern
compact gear), wire as follows per the MIDI TRS Type A standard:

| TRS Contact | MIDI Signal | Connection        |
|-------------|-------------|-------------------|
| Tip         | MIDI Pin 5  | R4 from D6 (TX)   |
| Ring        | MIDI Pin 4  | R5 from 3.3V      |
| Sleeve      | MIDI Pin 2  | GND               |

## Footswitch Wiring

Simple two-wire connection:

```
    XIAO D1 (GPIO3) o--------/ /--------o XIAO GND
                            SW1
                     (normally open momentary)
```

The internal pull-up resistor (~45k ohm) on GPIO3 holds the pin HIGH
when the switch is open. Pressing the footswitch pulls the pin to GND
(LOW), which the firmware detects as a press.

## Power

The XIAO ESP32-C3 is powered via its USB-C port (5V). No additional
power supply is needed. The 3.3V regulator on the board provides power
for the GPIO, LED, and MIDI output circuits.

Total current draw estimate:
- ESP32-C3: ~50mA typical
- RGB LED (one channel at a time): ~5-6mA
- MIDI output: ~5mA
- Total: ~60mA (well within USB power)
