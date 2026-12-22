# opencore-l5p-rgb

`L5pRgbDxe.efi` is a small OpenCore UEFI driver (about 12 KB) that sets the 4-zone RGB keyboard backlight on Lenovo Legion 5 / 5 Pro, LOQ and IdeaPad Gaming 3 laptops **before macOS boots**. The keyboard controller keeps the last setting it was sent, so the colour stays on after macOS starts. No kext or macOS app is needed for it.

`L5pRgbSetup.efi` is a small graphical setup screen you open from the OpenCore boot picker. It lets you pick the effect and the colour of each zone, shows each change on the keys straight away, and saves your choice as `EFI/OC/RgbProfiles/boot.cfg` on your EFI partition, where the driver reads it on every boot. You can also keep looks as named **profiles**, small text files on your EFI partition that the tool and the driver can load. It has the same look as [opencore-partmgr](https://github.com/Howarddj/opencore-partmgr): rounded panels and pills, dark and light themes, and it scales up on 4K screens.

![L5pRgb Setup, dark](docs/setup.png)
![L5pRgb Setup, light](docs/setup-light.png)

*The screen as it looks in QEMU. The warning pill appears there because QEMU has no Legion keyboard. On a real laptop it says "Keyboard 048d:xxxx - live preview".*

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

1. Download `L5pRgbDxe.efi` and `L5pRgbSetup.efi` from [Releases](../../releases), or build them yourself (see below).
2. Copy `L5pRgbDxe.efi` to `EFI/OC/Drivers/` and `L5pRgbSetup.efi` to `EFI/OC/Tools/`.
3. Add the driver in `config.plist → UEFI → Drivers`. `Arguments` can be left empty if you'll use the setup screen:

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

4. Add the setup screen in `config.plist → Misc → Tools`:

```xml
<dict>
    <key>Arguments</key>
    <string></string>
    <key>Auxiliary</key>
    <false/>
    <key>Comment</key>
    <string>Keyboard lighting</string>
    <key>Enabled</key>
    <true/>
    <key>Flavour</key>
    <string>Auto</string>
    <key>FullNvramAccess</key>
    <false/>
    <key>Name</key>
    <string>Keyboard RGB</string>
    <key>Path</key>
    <string>L5pRgbSetup.efi</string>
    <key>RealPath</key>
    <false/>
    <key>TextMode</key>
    <true/>
</dict>
```


You can also use ProperTree's *OC Snapshot* to add both entries. Afterwards, set `TextMode` to `true` on the tool.

The setup screen needs a graphics output of at least 800x700. On a smaller screen it prints a message and exits.

## Setup screen

Choose **Keyboard RGB** in the boot picker. If `Auxiliary` is `true`, press Space first to show it.

| Key | Action |
|---|---|
| Up / Down / Tab | Select a row (rows that don't apply to the effect are skipped) |
| Left / Right | Change the value: effect, brightness, speed, zone (all or 1-4), the next palette colour (red, orange, yellow, green, cyan, blue, purple, pink, white, black), or on the *Profile* row, load the previous or next profile |
| Enter on *Colour* | Type an exact hex colour, e.g. `ff4000`, for the selected zone (or all four) |
| S | *Save for boot*: save as `boot.cfg` on the EFI partition and exit |
| R | Remove saved settings and reset |
| P | Save the current look as a profile (asks for a name) |
| D, D | Delete the selected profile (press D twice) |
| T | Switch between dark and light |
| Esc / Q | Exit without saving (the keyboard goes back to how it boots) |

The four blocks at the top show each zone's colour. The zone you are editing has a blue ring.

### Mouse and trackpad

Everything on the screen is clickable: the pills, the colour swatches, the hex box, the four zone blocks (click one to edit just that zone, click it again for all zones), the profile pills and the buttons. The hex and profile-name boxes still need the keyboard.

The setup screen uses whatever pointer the firmware offers, and the bottom right of the screen says which one it has seen ("Pointer: mouse/trackpad", or "none detected" until you move it). Many firmwares offer none. OpenCore ships `UsbMouseDxe.efi` and `Ps2MouseDxe.efi`: add them to `UEFI → Drivers` if the pointer doesn't work. Trackpads on the I2C bus (common in recent laptops) usually have no UEFI driver at all, so use the keyboard there, or a USB mouse.

**Remove saved** (R) deletes `boot.cfg` (and the firmware variable older versions used), so the driver goes back to its config.plist `Arguments` from the next boot.

**Upgrading from v0.6.1 or older:** those versions saved to a firmware (NVRAM) variable. That variable is no longer read, because a saved variable was linked to a very slow reboot on at least one laptop. Open the setup tool once: it still shows the old saved look, and *Save for boot* (S) moves it to `boot.cfg` and deletes the variable. *Remove saved* deletes it too.

## Profiles

A profile is a text file in `EFI/OC/RgbProfiles/` on the EFI partition, named `NAME.cfg`. Names are 1 to 24 letters, digits, `-` or `_`. The setup screen lists them on the *Profile* row: Left/Right loads one onto the keys straight away, `P` saves the current look under a name (it warns before replacing one), and `D` twice deletes the selected one. The folder is created the first time you save. Editing a value by hand clears the selection, since it is no longer exactly that profile.

The file uses the same options as the driver arguments. Only `effect`, `brightness`, `speed`, `color` and `zones` are read, and `#` starts a comment, so you can write or copy them by hand:

```
# L5pRgb profile
effect=breath
brightness=1
speed=3
zones=00ff00,ffffff,ffffff,ffffff
```

To use one at every boot instead of the saved look, put `profile=NAME` in the driver's `Arguments`, e.g. `profile=Gaming`. If the file is missing the driver carries on with its other settings. Profiles are plain files, so you can back them up, share them or switch between them by editing one word in config.plist.

Settings are applied in this order, and later ones win:

1. Built-in defaults (static white, brightness 2)
2. The driver's `Arguments` in config.plist
3. The profile named by `profile=`
4. Settings saved with *Save for boot* (skipped if the driver has `nvram=off`)

Any `Arguments` on the tool entry, using the same options as below, set the setup screen's starting values when nothing has been saved yet.

## Animated effects

The keyboard firmware has only four effects of its own (static, breath, smooth, wave). The *Animated* row in the setup screen adds six more, played from the host: the tool sends a new static four-zone colour about 12 times a second while it is open. The ideas come from [4JX/L5P-Keyboard-RGB](https://github.com/4JX/L5P-Keyboard-RGB) (lightning, disco, christmas), [Legion-Controller](https://github.com/Eagle10021/Legion-Controller) (heartbeat, fire flicker) and the OpenRGB effects plugin (rainbow / spectrum cycle).

| Effect | What it does | Uses |
|---|---|---|
| Rainbow | spectrum cycle, each zone a quarter turn apart | speed |
| Heartbeat | lub-dub pulse in your zone colours | speed, colours |
| Fire | each zone flickers on its own in red and orange | speed |
| Lightning | dim glow in your zone colours with random white flashes | speed, colours |
| Disco | new random colours on every beat | speed |
| Christmas | red and green swap places | speed |

Limits: the animation runs only while the setup screen is open, because the boot driver cannot keep a timer running into the OS. If you *Save for boot* (or use `effect=fire` in the driver's `Arguments`, or a profile), the keyboard gets the first frame of the effect as a still picture at boot. For an effect that keeps moving at boot, use Breath, Smooth or a Wave. Quitting the tool also restores the boot look.

### Reactive effects

Modelled on the Razer Chroma effects of the same names: the keyboard goes dark and lights up when you press a key. The keyboard has only four lighting zones, not one LED per key, so a key press lights the whole zone it sits in. Each key is mapped to its zone from a photo of the real keyboard lit in its four zones (`src/fx.c`, table `mKeys`): zone 1 is the far left (Esc to about E/D/X and the left Ctrl/Fn/Win/Alt), zone 2 the left middle (about R to L, the number-row 4 to 9, and the whole space bar), zone 3 the right middle (P, `;`, the arrow keys, Enter, Backspace, right Shift) and zone 4 the right edge (Home/End/PgUp/PgDn, Delete and the whole numeric keypad). The edges are slightly different in each row, as on the real light guides.

The Linux helper reads real key codes, so the keypad is exact there. The setup tool only gets characters from the firmware, which cannot tell the keypad digits from the number-row digits, so in the setup tool a keypad digit lights the zone of the same digit on the number row. Assumes a US key layout in the firmware.

| Effect | What it does | Uses |
|---|---|---|
| Key fade | the zone lights up in its colour and fades out | speed (higher = faster fade), colours |
| Ripple | a ring spreads from the zone you pressed to its neighbours | speed, colours |
| Raindrop | like Ripple, but random drops of water start the rings, no key needed (blue) | speed |

Any key counts, including the ones that also drive the screen. These work only while the tool is open, because UEFI has no key-press hook the boot driver could use once it exits. At boot you get a dark keyboard (Key fade, Ripple) or a calm blue (Raindrop).

## Keeping the effect going after boot

Two parts, because UEFI code stops existing the moment the OS takes over (`ExitBootServices`):

1. **Until the OS starts**, the driver itself keeps an animated effect running. With `effect=rainbow` (or any animated effect that doesn't need key presses) it stays loaded and sends a frame about every 80 ms through the OpenCore picker, then stops cleanly when the OS starts. Turn it off with `animate=off`. If the keyboard stops answering it gives up after about 25 failures, so it can't get stuck. This is a timer callback doing a USB transfer, which the QEMU test exercises but real firmware may be pickier, so tell me if the picker misbehaves and use `animate=off`.
2. **Inside the OS**, `l5prgbd` (in `host/`) plays the same effects with the same engine and picks up the look you saved with the setup tool by reading `boot.cfg` from the mounted EFI partition (`/boot/efi`, `/efi` or `/boot` on Linux), so there is nothing to configure twice. Built-in effects (static, breath, smooth, wave) are sent once and the keyboard keeps running them by itself, so the program exits right away for those.

```
l5prgbd                         # use what the setup tool saved ("Save for boot")
l5prgbd effect=fire speed=3     # or give options like the driver's Arguments
l5prgbd --profile Gaming.cfg    # or a profile file copied from EFI/OC/RgbProfiles
l5prgbd --dry-run --frames 5 effect=disco   # print frames, no keyboard needed
l5prgbd --list                  # show matching keyboard interfaces
```

Settings saved by the setup tool (`boot.cfg`) override the others (add `nvram=off` to ignore them), the same order as the driver.

### Linux install

`l5prgbd` is a small background helper. It is **not** part of the EFI files: those only run during boot, and a Linux program can't be started from the EFI partition. The helper is a normal Linux service that picks up where the driver stops, plays the same effect, and reads back the look you saved with "Save for boot" (`boot.cfg` on the EFI partition, which must be mounted).

Download `l5prgbd-linux.tar.gz` from the latest release (or use `host/linux/` in a source checkout), unpack it and run:

```
sudo ./install.sh
```

It installs, starts and enables the service in one go. These are the only things it touches:

| Path | What it is |
|---|---|
| `/usr/local/bin/l5prgbd` | the program |
| `/etc/systemd/system/l5prgbd.service` | systemd service, enabled and started now and at every boot (runs as root, which it needs to read the saved look from firmware and to watch key presses for key fade and ripple) |
| `/etc/udev/rules.d/99-l5prgb.rules` | lets the program open the keyboard's hidraw device |
| `/etc/default/l5prgbd` | your options, e.g. `L5PRGBD_ARGS="effect=rainbow speed=2"`; created once and never overwritten |

If the hidapi library is missing it installs it with your package manager (`pacman`, `apt`, `dnf` or `zypper`); `--no-deps` stops that. Nothing is written to the EFI partition. `./install.sh --dry-run` prints everything it would do without changing anything, `--no-start` installs without starting, and `sudo ./install.sh --uninstall` removes it all (your options file is kept). Check it with `systemctl status l5prgbd`.

Built-in effects (static, breath, smooth, wave) run in the keyboard itself, so for those the service just sends the setting once and finishes; that is normal and not an error. Run from a source checkout without a built binary, the script builds it first (needs a C compiler, make, pkg-config and the hidapi development files: `hidapi` on Arch, `libhidapi-dev` on Debian/Ubuntu).

| OS | Build | Run at startup | Saved settings read from | Key fade / ripple |
|---|---|---|---|---|
| Linux (dry run tested, installer tested in a scratch tree) | `sudo ./install.sh` (see Linux install above) | the installer sets up the systemd service and udev rule | `boot.cfg` on the mounted EFI partition | yes, reads `/dev/input` (root or `input` group) |
| macOS (**not tested**) | `brew install hidapi`, then `make host HIDAPI=hidapi` | `host/macos/com.howarddj.l5prgbd.plist` (launchd) | `boot.cfg` on the EFI partition | not yet; they stay dim |
| Windows (**not tested**) | MinGW or MSVC with hidapi | `host/windows/install-task.ps1` (as administrator) | `boot.cfg` (mount the EFI partition first) | not yet; they stay dim |

The OS-side program was only run here in dry-run mode (frames and bytes), without the keyboard, and the macOS and Windows code paths are written but never executed. Only the Linux binary is built by CI and attached to releases. If `l5prgbd` doesn't see your saved look (EFI partition not mounted), pass the options on the command line or with `--profile FILE` instead.

## Arguments

All arguments are optional and separated by spaces.

| Argument | Values | Default |
|---|---|---|
| `effect=` | `static`, `breath`, `smooth`, `wave-left`, `wave-right`, `off`, or an animated one: `rainbow`, `heartbeat`, `fire`, `lightning`, `disco`, `christmas`, `keyfade`, `ripple`, `raindrop` | `static` |
| `color=` | `RRGGBB`: one colour for all four zones | `ffffff` |
| `zones=` | `RRGGBB,RRGGBB,RRGGBB,RRGGBB`, from left to right | – |
| `brightness=` | `1` or `2` | `2` |
| `speed=` | `1` to `4` (breath, smooth and wave only) | `2` |
| `theme=` | `dark` or `light`: starting theme of the setup screen (the driver ignores it) | `dark` |
| `animate=` | `on`, `off`: keep an animated effect running until the OS starts | `on` |
| `profile=` | name of a profile in `EFI/OC/RgbProfiles` (no `.cfg`), e.g. `Gaming` | – |
| `nvram=` | `on` or `off`: use the settings saved from the setup screen (`boot.cfg`) | `on` |
| `pid=` | extra USB product ID to accept, e.g. `c9a3` | – |
| `retries=` | number of 100 ms retries while waiting for USB, if the keyboard isn't found yet | `10` |
| `verbose` | print progress to the screen | off |

`color` and `zones` affect `static`, `breath`, `heartbeat`, `lightning`, `keyfade` and `ripple`. `smooth` and the wave effects always use the controller's built-in rainbow.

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
- **The setup screen says "Could not write EFI/OC/RgbProfiles/boot.cfg":** the EFI partition is read-only or full.
- **The setup screen doesn't appear or shows text only:** set `TextMode` to `true` on the tool entry, and check that the screen is at least 800x700.
- **"Could not write EFI/OC/RgbProfiles":** the EFI partition is read-only or the tool couldn't find it. The tool looks on the volume it was started from, then on every other FAT volume that has `EFI/OC`.
- **The colour resets when macOS starts:** something in macOS is sending its own report. Nothing in a standard OpenCore setup does that.
- The driver always returns success, so a missing keyboard can never stop your Mac from booting.

## Build

On Arch:

```sh
sudo pacman -S clang lld make
make            # build/L5pRgbDxe.efi    OpenCore driver
                # build/L5pRgbSetup.efi  boot-picker setup screen
                # build/L5pRgbApp.efi    driver code as a UEFI Shell app, for testing
make test       # host unit test of argument parsing + report bytes
make qemu-test  # boots OVMF in QEMU and drives the driver + setup screen (needs qemu-system-x86, edk2-ovmf)
make qemu-mouse-test OC_ZIP=OpenCore-1.0.8-RELEASE.zip   # the same screen, clicked with a USB mouse
```

You don't need EDK2. `src/efi.h` contains the few UEFI definitions the code uses, and `src/l5p.c` holds the parts shared by the driver and the setup screen, and `src/profiles.c` the profile files. `src/gfx.c` is a small software renderer for it, using DejaVu Sans (see `fonts/LICENSE-DejaVu`); `tools/mkfont.py` and `tools/mkicons.py` regenerate the font and icon data. On every push, CI runs these tests, including the mouse one (it downloads OpenCore's `UsbMouseDxe.efi` for QEMU's USB mouse). The QEMU test presses keys in the setup screen, saves with Save for boot and as a profile, checks that the driver reads both, then removes them again. Whenever a `v*` tag is pushed, CI attaches all three `.efi` files to a release.

On Arch, OVMF is in `/usr/share/edk2/x64/`, so run `make qemu-test OVMF_CODE=/usr/share/edk2/x64/OVMF_CODE.4m.fd OVMF_VARS=/usr/share/edk2/x64/OVMF_VARS.4m.fd`.

## Credits / licence

The protocol was reverse-engineered by the [L5P-Keyboard-RGB](https://github.com/4JX/L5P-Keyboard-RGB) project. This driver is licensed GPL-3.0, the same as that project. Use it at your own risk.
