# H3LIS331DL Driver (STM32 Blue Pill, SPI)

A from-scratch SPI driver for the ST H3LIS331DL high-g accelerometer (SparkFun breakout), running on an STM32F103 Blue Pill. It streams calibrated X/Y/Z acceleration in milli-g over USB serial.

Written in C++ on top of ST's HAL. The driver was built from the datasheet without using an existing library.

## Hardware

- SparkFun H3LIS331DL breakout (±100/200/400 g, 3.3V only)
- STM32F103C8 Blue Pill
- ST-Link V2 (flashing/debug)

| Breakout | Blue Pill | Role |
|---|---|---|
| SCL | PA5 | SCK |
| SDA | PA7 | MOSI |
| SA0 | PA6 | MISO |
| CS | PA4 | Chip select |
| VCC | 3.3V | |
| GND | GND | |

The CS jumper on the breakout has to be desoldered for SPI mode. When it's closed, CS is tied high and the chip only talks I2C.

## Build & run

1. Open `stm32-spi/` (not the repo root) in VS Code with the STM32Cube extension and build.
2. Flash with `./flash.sh` (OpenOCD + ST-Link).
3. Unplug and replug the Blue Pill's USB (see the re-enumeration note below).
4. Keep the board flat for the first ~3 seconds. That's when calibration runs.
5. View the output: `screen /dev/cu.usbmodem* 115200` (quit: Ctrl+A, K, Y)

## Sample output (flat, calibrated)

```
X: -3 Y: 21 Z: 1055
X: 46 Y: -77 Z: 1006
X: -52 Y: 70 Z: 1055
X: 95 Y: -28 Z: 1104
```

## Code layout

```
main.c          (CubeMX)  startup, clocks, peripheral init → calls app_main()
app.cpp         app       calibration, read loop, USB printing
h3lis331dl.h/.cpp  driver register read/write, burst XYZ read, conversion to mg
HAL             (ST)      STM32 SPI / GPIO / USB
```

---

## Dev notes

### Goal
Get the SparkFun H3LIS331DL breakout working with my own driver for basic operations: read acceleration and show it live in a terminal.

### Arduino Uno + I2C (`arduino-i2c/`, kept for reference)
- The I2C scanner found the sensor at address 0x19.
- First bug: every breakout pin was in the same breadboard row, which shorted 3.3V to GND and held SDA/SCL low.
- The Uno's internal pull-ups pull the I2C lines up to 5V. Turning them off after `Wire.begin()` worked, since I2C is open-drain and the breakout's own pull-ups go to 3.3V.
- SPI lines are actively driven high to 5V and software can't change that, so SPI on the Uno would put 5V into a 3.6V chip. Moving to the Blue Pill (3.3V) fixes this.

### STM32 Blue Pill + SPI
- Tools: CubeMX, VS Code + ST extension, ST-Link V2, OpenOCD
- CubeMX settings and why:
  - CPOL: High
    - SPC idles high when CS is high (no transfer)
  - CPHA: 2 Edge
    - data is captured on the rising edge, which is the 2nd edge since CPOL is high (SPI mode 3)
  - SPI clock: 4.5 MHz (72 MHz / 16)
    - under the 10 MHz max of the H3LIS331DL
  - PA4: GPIO_Output, initial High
    - this is CS | High = sensor not selected
    - pull low to start each SPI transaction, back high to end it
  - PC13: GPIO_Output
    - onboard LED (active-low: LOW = on)
    - blinking it first proved the toolchain
- The ST-Link clone's firmware is too old for ST's tools, so flashing goes through OpenOCD (`flash.sh`).

### Register access
- Command byte = RW bit (7) | MS/auto-increment bit (6) | 6-bit address
  - The datasheet numbers bits in send order, so its "bit 0" is the MSB.
- Read one register: send command + 1 dummy byte. The value comes back in the 2nd byte.
  - SPI is full duplex. Only the master runs the clock, so the dummy byte provides the 8 clocks the chip needs to send its answer.
- Write: clear bits 7/6 with `& 0x3F`, then send command + data byte.
- WHO_AM_I (0x0F) returns 0x32. That was the first proof the whole SPI path worked.
- CTRL_REG1 = 0x27: normal mode, 50 Hz, XYZ enabled. Built from field constants (PM | DR | AXES).
  - The chip boots powered down, so this write is what turns it on.

### Reading XYZ
- Burst read: command 0xE8 = 0x28 | READ (0x80) | AUTO_INC (0x40)
  - 7-byte transfer: 1 command + 6 dummy bytes. Data comes back in rx[1]-rx[6].
  - Order: X_L, X_H, Y_L, Y_H, Z_L, Z_H (low byte first)
- Conversion: (high << 8) | low → int16_t → >> 4 → × 49 mg
  - The 12-bit value sits in the top of 16 bits, so >> 4 removes the 4 padding bits.
  - Cast to int16_t BEFORE shifting so negative values stay negative.
  - The result goes in int32_t, because 2047 × 49 doesn't fit in int16_t.
- 49 mg/count comes from the ±100 g range: 100 g / 2048 counts.

### USB serial
- CubeMX: USB Device FS + CDC (virtual COM port)
- Clock: 8 MHz crystal (HSE) → PLL ×9 = 72 MHz, USB ÷1.5 = 48 MHz
  - USB needs an exact 48 MHz, and the internal oscillator isn't accurate enough.
- The SPI prescaler changed to /16. The old one would have given 36 MHz at the new clock.
- Printing: snprintf into `char buf[64]` → CDC_Transmit_FS, integer mg only
- Problem: the board showed up on the Mac but no data came through
  - GDB showed dev_state = 1 (DEFAULT), so the device was never configured.
  - The Blue Pill has a fixed pull-up on D+, so after flashing the Mac doesn't see a disconnect and never re-enumerates.
  - Fix for now: unplug/replug USB after every flash.
  - TODO: pull PA12 low for ~10 ms at startup to force re-enumeration.

### Calibration
- Measured offsets when flat: X ≈ +120, Y ≈ +115, Z ≈ +740 mg
  - The datasheet allows a ±1 g zero-g offset (Table 3).
- At startup: average 50 reads, 20 ms apart (1 / 50 Hz = 20 ms, so each read gets a new sample)
  - X/Y offset = average, Z offset = average − 1000 (flat should read +1 g)
- Results after: flat ≈ 0 / 0 / +1000, upside down ≈ −1000
- Noise is still about ±100 mg. Calibration re-centers the readings but doesn't reduce noise.
- The board must be flat for the first few seconds after power-up.
