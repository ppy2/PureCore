# External MCLK (v2.1)

> Русская версия: [EXTERNAL-MCLK.ru.md](EXTERNAL-MCLK.ru.md)

PureCore v2.1 uses a single unified DTB containing both clock trees:

- **Internal PLL** (default): RV1106 GPLL generates the audio MCLK.
- **External MCLK**: 45.1584 MHz / 49.152 MHz oscillators feed the I2S MCLK input.

The internal PLL mode unexpectedly delivers excellent sound quality: this is
noted by many experts and listeners. External clocking is therefore a
**facultative/optional** enhancement, not a requirement for good sound; the
default open-jumper PLL configuration is a fully valid high-quality mode.

The active source is selected by a hardware jumper on **GPIO4_C0** and is read
once by the `rockchip_i2s_tdm` driver during probe. No DTB swap and no web
interface are required.

## LuckFox Pico Pro/Max pins

The table lists the LuckFox Pico Pro/Max module pins relevant to PureCore
clocking and I2S (the pinout is identical on RV1106G2 and RV1106G3 boards).
Pin numbers follow the module pinout; GPIO numbers are the RV1106 GPIO names
used in the DTS.

| Pin | GPIO | DTS signal | Direction / purpose |
|----:|------|------------|---------------------|
| 31 | GPIO4_C0 (Linux GPIO 144, 1.8 V domain) | `mclk-source-gpios` | **Mode jumper input**, internal pull-up. Open = internal PLL, short to GND = external MCLK. |
| 32 | GPIO4_C1 (Linux GPIO 145, 1.8 V domain) | spare | Free reserve pin; do not connect unless needed. |
| 33 | GND | — | Ground pin; use with pin 31 for the mode jumper. |
| 20 | GPIO1_D1 | `freq-domain-gpios` / `i2s0_mclkin` `select-gpios` | **MCLK_SEL output** driven by the driver/gpio-mux-clock. Not the mode jumper; do not short. Low = 49.152 MHz (48k family), high = 45.1584 MHz (44.1k family). |
| 26 | GPIO2_A2 | `i2s0_mclk` | I2S MCLK: output in PLL mode, input in external mode. Connect the external 45/49 MHz clock here through the board clock circuit. |
| 24 | GPIO2_A0 | `i2s0_sclk` | I2S BCLK (SCLK). |
| 25 | GPIO2_A1 | `i2s0_lrck` | I2S LRCK. |
| 21 | GPIO2_A4 | `i2s0_sdo0` | I2S SDO0. |
| 34 | GPIO2_A7 | `i2s0_sdo1_sdi3` | I2S SDO1 (shared with SDI3). |
| 29 | GPIO2_A6 | `i2s0_sdo2_sdi2` | I2S SDO2 (shared with SDI2). |
| 27 | GPIO2_A3 | `i2s0_sdo3_sdi1` | I2S SDO3 (shared with SDI1). |
| 19 | GPIO1_D0 | `dsd-enable-gpios` | DSD_ON output. |
| 10 | GPIO1_D3 | `mute-gpios` | Mute output. |
| 22 | GPIO2_A5 | `mute-inv-gpios` / `i2s0_sdi0` | Occupied by mute-inverted / SDI0; do not use for the jumper. |

**Important:** GPIO4_C0 and GPIO4_C1 are in the 1.8 V domain. Do not apply
3.3 V or 5 V to them. GPIO1_D1 (pin 20) is a working clock-select output and
must not be used for the mode jumper.

## Jumper wiring

Use a 2-pin jumper between **pin 31 (GPIO4_C0)** and **pin 33 (GND)**:

- **Jumper open** — internal pull-up → internal PLL (factory default, stereo
  PCM up to 768 kHz and native DSD64–512 work as before).
- **Jumper closed** — GPIO4_C0 pulled to GND → external MCLK from the 45.1584 /
  49.152 MHz clock source.

Change the jumper only while the board is powered off, then reboot. The driver
samples the jumper once at probe; it does not support hot switching.

> Do not close the jumper until the external clock source is connected and
> powered. With external mode selected and no MCLK present, the I2S output is
> silent.

## External clock requirements

- **45.1584 MHz** for the 44.1 kHz family (44.1/88.2/176.4/352.8/705.6 kHz
  LRCK, DSD64–DSD512 44.1 family).
- **49.152 MHz** for the 48 kHz family (48/96/192/384/768 kHz, DSD64–DSD512 48
  family).
- `MCLK=1024` (`/etc/i2s.conf`) is required, matching the oscillator
  frequencies above.
- The two domains are selected automatically by the driver on GPIO1_D1
  (pin 20, MCLK_SEL); the external clock circuit must switch between the
  45.1584 MHz and 49.152 MHz sources accordingly.

## Verification

After boot:

```sh
cat /sys/devices/platform/ffae0000.i2s/mclk_source
# pll      -> jumper open / internal PLL
# external -> jumper closed / external MCLK

dmesg | grep -E 'MCLK source jumper|mclk_ext|clk_44|clk_48|MCLK source parent'
```

Expected logs:

- PLL mode:
  `MCLK source jumper = pll`
- External mode:
  `MCLK source jumper = external`
  `MCLK source parent set to external clock`

`S94ioi2s` reads `/sys/devices/platform/ffae0000.i2s/mclk_source` and writes
the matching clock-routing register (`0x007c003c` for PLL, `0x007c001c` for
external). `/etc/i2s.conf` `MODE=` is used only as a fallback if the sysfs file
is unavailable.

## Status

- The unified DTB, driver patch, jumper input and PLL regression test are in
  the main development tree (`master`, v2.1).
- PLL sound quality is highly regarded by experts; external MCLK remains an
  optional upgrade path.
- PLL mode was verified on the PureCore test board (48 kHz PCM and DSD512,
  zero XRUNs).
- The external mode path is implemented and documented; it must be validated
  on hardware with the actual 45.1584/49.152 MHz clock source and jumper.
