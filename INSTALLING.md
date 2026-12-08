# Installing RTS-CE (GPLv3 §6 Installation Information)

This describes how to build RTS-CE, or a modified version of it, and install it on an RTS-1 or
RTS-2 controller. Installation uses the STM32 microcontroller's built-in USB DFU bootloader, which
is in the chip's ROM and can't be erased. No keys, signatures or RealTime CNC tools are needed.

> **After installing or updating,** check the settings and test on the bench, with the motors free to
> turn, before you run a job on a machine.

There is one image per board: `rts-ce-rts1.bin` for the RTS-1 and `rts-ce-rts2.bin` for the
RTS-2. An image installed on the wrong board refuses to drive any motor or switch pins, reports
an alarm that names the right image, and still accepts `$DFU`, so you can install the right one.

## 1. What installing does

RTS-CE is linked at the start of flash (0x08000000) and can use all 256 KB. **Installing it
replaces everything in flash, including the stock RTS firmware.** Your settings
are not in flash, so they are kept (see section 7).

To go back to the stock RTS firmware, see section 5.

## 2. Build

See [README.md](README.md). Both builds produce `rts-ce-rts1.bin` or `rts-ce-rts2.bin`, a plain
binary to be written at 0x08000000. The firmware version comes from
`RTSCE_VERSION_MAJOR/MINOR/PATCH` in `cmake/defines.list` and is shown by `$I` as
`[PLUGIN:RTS-CE vX.Y.Z]`.

## 3. Install

### 3.1 Put the board in DFU mode

Either:

- **BOOT0 button** (always works, whatever is installed): hold the BOOT0 button on the board,
  reset or power-cycle the board, then release the button.  The BOOT0 button is a small push
  button switch labelled SW1 on the PCB.
- **From a running RTS-CE:** send `$DFU` from your G-code sender or a terminal. It is accepted in
  Idle, Alarm or e-stop (for example with only USB connected), not while the machine is moving. The board restarts in DFU mode.

In DFU mode the board shows up as USB device 0483:DF11, "STM32 BOOTLOADER" (or "DFU in FS Mode").
To leave DFU mode without installing anything, reset or power-cycle the board.

### 3.2 Write the image with STM32CubeProgrammer (recommended)

[STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html) is ST's free
programming tool for Windows, macOS and Linux (x86-64). It is also included with STM32CubeIDE.
On Windows, installing it also installs the driver for the DFU device.

With the board in DFU mode:

```sh
STM32_Programmer_CLI -c port=usb1 -w rts-ce-rts1.bin 0x08000000 -v -s 0x08000000
```

`-c port=usb1` connects to the first DFU device, `-w ... 0x08000000` writes the image at the start
of flash, `-v` verifies it, and `-s 0x08000000` starts it. The STM32CubeProgrammer window can do the
same: connect over USB, open the `.bin`, set the address to 0x08000000, and click Download.

### 3.3 Alternative: dfu-util

[dfu-util](https://dfu-util.sourceforge.net/) (0.9 or later) is free software that also runs on
ARM Linux, such as a Raspberry Pi, where STM32CubeProgrammer isn't available.

```sh
dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D rts-ce-rts1.bin
```

`-a 0` selects internal flash, `-s 0x08000000` is the start address, and `:leave` starts the new
image when writing is done. Some versions print an error about the final status request after
`:leave`; if the transfer itself completed, it can be ignored.

dfu-util needs the WinUSB driver on Windows: with the board in DFU mode, run
[Zadig](https://zadig.akeo.ie/), choose "STM32 BOOTLOADER" (Options > List All Devices if it isn't
shown), select **WinUSB** and click Install Driver. This replaces ST's driver for that device.
macOS needs no driver. On Linux, add a udev rule so you can use the device without root, for
example in `/etc/udev/rules.d/50-stm32-dfu.rules`:

```
SUBSYSTEM=="usb", ATTR{idVendor}=="0483", ATTR{idProduct}=="df11", MODE="0660", TAG+="uaccess"
```

### 3.4 After installing

After the image starts, the board shows up as a USB serial port (0483:5740, "RTS-CE").
Connect with any grbl-compatible sender, or a terminal, and send `$I` to see the build information.

## 4. Recovery

The DFU bootloader is in ROM, so the board can always be recovered: if an install is interrupted,
or an image doesn't start, hold BOOT0, reset the board and install again.

## 5. Going back to the stock RTS firmware

RealTime CNC's RTS-X software can restore the stock RTS firmware.  Connect your controller running
RTS-CE and start the RTS-X software.  The software will guide you through the restore process.

## 6. Notes

- The USB vendor and product ID of RTS-CE are set with `RTSCE_USB_VID` and `RTSCE_USB_PID` in
  `cmake/defines.list` (0483:5740). RTS-CE is a standard CDC-ACM device, so no driver install is 
  needed for it on Windows 10 or later, macOS or Linux.
- The DFU device (0483:DF11) is ST's ROM bootloader; its protocol is described in ST application
  note AN3156.

## 7. Settings and the EEPROM

RTS-CE keeps its settings in the board's I2C EEPROM, in its own region (0x2000 to 0x2FFF). It never
writes the region the stock RTS firmware uses (0x0000 to 0x1FFF), so going back to the stock firmware
keeps the board's settings. On the first start RTS-CE finds no settings of its own and loads
grblHAL's defaults.

Axis order is X, Y, Z, A. The two Y motors (drivers 2 and 3) share the Y settings; `$376` makes A
rotary or linear.

**RTS-1 stepper drivers** (DRV8452), per axis:

| Setting | Meaning | Default |
|---|---|---|
| `$140`-`$143` | Run current, mA (0 to 5000) | 500 |
| `$150`-`$153` | Microsteps (1, 2, 4 ... 256) | 16 |
| `$200`-`$203` | Hold current, % of run current | 50 |

Set the currents for your motors before running them. Changing the microsteps does not change the
steps/mm settings (`$100`-`$103`); set those to match.

On both boards the stepper drivers stay enabled at all times; grblHAL's stepper enable and `$1`
(idle delay) don't switch them off. At standstill the RTS-1 drivers drop to the hold current. On
the RTS-2 the drivers are reset (enable pulsed low for 100 ms) at start-up and when the machine
leaves e-stop.

## 8. Inputs, outputs and e-stop

| Board connector | grblHAL |
|---|---|
| Probe | Probe (`G38.x`); invert with `$6` |
| Tool setter | Tool setter probe: select it with `P1` on the probe command (`G38.2 Z-20 F100 P1`); invert with `$6`. Shown as `J` in complete status reports (`I` for the probe); `Pn:P` shows the selected probe |
| INPUT0-INPUT7 | Aux inputs 0-7 (`M66 P0`-`P7`) |
| OUT0-OUT3 | Aux outputs 0-3 (`M62`-`M65 P0`-`P3`) |
| Status LED | Shows the machine state (below) |

The probe, tool setter, inputs and outputs are on the board's I/O expander. RTS-CE reads the
inputs when they change (a few hundred microseconds) and at least every 10 ms, and writes outputs
within 1 ms.

**Status LED:**

| LED | Machine state |
|---|---|
| Slow blink (1 s on, 1 s off) | Idle |
| Steady on | Running: program, jog, homing or check mode |
| Blinking twice a second | Feed hold, safety door or tool change |
| Fast blink (four times a second) | Alarm |
| Two short flashes, then a pause | E-stop (motor supply off or out of range) |
| Off | Sleep |

RTS-CE drives the LED only when it is running on the right board and has found the I/O expander. In DFU mode RTS-CE is not running and the LED is not driven by it.

**E-stop:** the e-stop button removes motor power. RTS-CE watches the motor supply and goes into
e-stop as soon as it is lost (or out of range). When the supply has been back for 200 ms, RTS-CE
leaves e-stop by itself and resets the stepper drivers as at start-up. Clear any remaining alarm
with `$X` (your sender's unlock button). If the motor supply is off when RTS-CE starts, it starts
in e-stop.

## 9. Homing

Homing is off by default. Turn it on with `$22=1`, then set the direction (`$23`), seek and feed
rates (`$25`, `$24`), pull-off distance (`$27`) and which axes home in which pass (`$44`-`$46`).
Both Y motors are squared while homing.

**RTS-2 (switches):** each driver has a home switch: X, Y1, Y2, Z and A. The X, Y and Z switches
can also act as hard limits (`$21`); A's switch is used for homing and shows in the status report
(`Pn:A`), but cannot raise a hard-limit alarm. Switch polarity is set per axis with `$5`.

**RTS-1 (sensorless):** the RTS-1 has no switches; the stepper drivers detect the stall when an
axis reaches its end. Homing is a fast seek until the stall, then the pull-off; there is no slow
second approach.

| Setting | Meaning | Default |
|---|---|---|
| `$210`-`$213` | Stall threshold per axis (0 to 4095; lower is more sensitive) | 200, 200, 120, 200 |

- The seek rate (`$25`) must be fast enough for stall detection; stall detection starts only once
  the axis has reached that speed, so allow enough travel to accelerate before the end stop.
- If homing stops early, raise the threshold for that axis; if it doesn't stop at the end stop,
  lower it. The run current (`$140`-`$143`) affects the detection too.
- Keep the pull-off (`$27`, default 3 mm on the RTS-1) long enough for the axis to reach the seek
  rate before it gets back to the stop: stall detection starts about `$25` / acceleration + 30 ms
  into the move (about 1.2 mm at 1000 mm/min and 208 mm/s²). A second homing started closer to
  the stop than that may push against the stop without detecting it.
- Single-axis homing commands (`$HX`, `$HY` ...) need `$22=3` (homing plus single-axis commands).
- Hard limits (`$21`) don't apply on the RTS-1.

## 10. Spindle

Three spindles are available; choose the active one with `$395`.

**On/off spindle:** OUT0 switches the spindle (for a relay-switched spindle or router); no speed
or direction control. While it is selected, use OUT0 only for the spindle (don't also use
`M62`-`M65 P0`).

**PWM spindle:** PWM output on the spindle PWM connector (PA0), frequency `$33`, speed range
`$30` / `$31`, inversion `$16`. OUT0-OUT3 remain aux outputs.

**Redline VFD:** Modbus RTU over the board's RS-485 port.

| Setting | Meaning | Redline value |
|---|---|---|
| `$374` | Modbus baud rate | 9600 (default) |
| `$460` | VFD Modbus address | 1 (default) |
| `$30` | Maximum spindle speed: the RPM at the VFD's maximum frequency | 24000 |
| `$340` | At-speed tolerance, % (0 = off) | as needed |

RTS-CE sends speed as a percentage of `$30` and reads the output frequency back on the same
scale, so `$30` must match the VFD's maximum frequency (400 Hz = 24000 RPM on a 2-pole spindle).
In e-stop RTS-CE sends a stop command and then stops polling the VFD, so a VFD with a
communication timeout stops on its own as well.

