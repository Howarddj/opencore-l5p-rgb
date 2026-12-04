# opencore-l5p-rgb

`L5pRgbDxe.efi` is a small OpenCore UEFI driver (about 6 KB) that sets the 4-zone RGB keyboard backlight on Lenovo Legion 5 / 5 Pro, LOQ and IdeaPad Gaming 3 laptops **before macOS boots**. The keyboard controller keeps the last setting it was sent, so the colour stays on after macOS starts. No kext or macOS app is needed for it.

The keyboard protocol comes from [4JX/L5P-Keyboard-RGB](https://github.com/4JX/L5P-Keyboard-RGB): one 33-byte HID feature report (ID `0xCC`) sent to the ITE `048d:c9xx` controller. This driver sends that same report from UEFI through `EFI_USB_IO_PROTOCOL`.

## Supported keyboards

| USB ID | Model |
|---|---|
| `048d:c995` / `c994` / `c993` | 2024 Legion 5 Pro / Legion 5 / **LOQ** |
| `048d:c985` / `c984` / `c983` | 2023 Legion 5 Pro / Legion 5 / **LOQ** |
| `048d:c975` / `c973` | 2022 Legion 5 / IdeaPad Gaming 3 |
| `048d:c965` / `c963` | 2021 Legion 5 / IdeaPad Gaming 3 |
| `048d:c955` | 2020 Legion 5 |

To check yours on Linux, run `lsusb | grep 048d`. If nothing is listed, your keyboard is probably white-only or per-key (Legion 7) and this driver won't work with it. If your ID is close to these but not in the list, try `pid=XXXX` (see below).

## Install

1. Download `L5pRgbDxe.efi` from [Releases](../../releases), or build it yourself (see below).
2. Copy it to `EFI/OC/Drivers/`.
3. Add an entry in `config.plist → UEFI → Drivers`:

```xml
<dict>
    <key>Arguments</key>
    <string>effect=static zones=ff0000,ff8800,00ff00,0088ff brightness=2</string>
    <key>Comment</key>
    <string>Legion keyboard RGB</string>
    <key>Enabled</key>
    <true/>
    <key>LoadEarly</key>
    <false/>
    <key>Path</key>
    <string>L5pRgbDxe.efi</string>
</dict>
```

You can also use ProperTree's *OC Snapshot* to add the entry, then fill in `Arguments` yourself.

## Arguments

All arguments are optional and separated by spaces.

| Argument | Values | Default |
|---|---|---|
| `effect=` | `static`, `breath`, `smooth`, `wave-left`, `wave-right`, `off` | `static` |
| `color=` | `RRGGBB`: one colour for all four zones | `ffffff` |
| `zones=` | `RRGGBB,RRGGBB,RRGGBB,RRGGBB`, from left to right | – |
| `brightness=` | `1` or `2` | `2` |
| `speed=` | `1` to `4` (breath, smooth and wave only) | `2` |
| `pid=` | extra USB product ID to accept, e.g. `c9a3` | – |
| `retries=` | number of 100 ms retries while waiting for USB, if the keyboard isn't found yet | `10` |
| `verbose` | print progress to the screen | off |

`color` and `zones` only affect `static` and `breath`. `smooth` and the wave effects always use the controller's built-in rainbow.

Examples:

```
effect=static color=ff0000
effect=breath speed=3 zones=ff0000,ff0000,0000ff,0000ff
effect=wave-right speed=2 brightness=2
effect=off
```

## Troubleshooting

- **Nothing changes:** the driver's output scrolls past before the boot picker appears, so test it from OpenShell instead. Copy `L5pRgbApp.efi` (from `make app` or the CI artifact) next to `OpenShell.efi`, start the shell, and run `fs0:\EFI\OC\Tools\L5pRgbApp.efi verbose color=ff0000`. If you see `no supported keyboard found`, set `retries=30`, or check that `UEFI → ConnectDrivers` is `true`.
- **`rejected the report`:** your keyboard uses a different protocol. Please open an issue and include your `lsusb` output.
- **The colour resets when macOS starts:** something in macOS is sending its own report. Nothing in a standard OpenCore setup does that.
- The driver always returns success, so a missing keyboard can never stop your Mac from booting.

## Build

On Arch:

```sh
sudo pacman -S clang lld make
make            # build/L5pRgbDxe.efi  (OpenCore driver)
make app        # build/L5pRgbApp.efi  (same code as a UEFI Shell app, for testing)
make test       # host unit test of argument parsing + report bytes
```

You don't need EDK2. `src/efi.h` contains the few UEFI definitions the driver uses. CI builds the driver on every push, boots the app variant in QEMU/OVMF as a smoke test, and attaches `L5pRgbDxe.efi` to a release whenever a `v*` tag is pushed.

## Credits / licence

The protocol was reverse-engineered by the [L5P-Keyboard-RGB](https://github.com/4JX/L5P-Keyboard-RGB) project. This driver is licensed GPL-3.0, the same as that project. Use it at your own risk.
