#!/usr/bin/env python3
"""Boot OVMF in QEMU and exercise the driver and the setup screen from the UEFI Shell.

QEMU's emulated USB keyboard (0627:0001) stands in for the Legion controller via vid=/pid= overrides; it rejects the
feature report, which is expected. The setup screen is graphical, so the test watches the framebuffer (screendump)
to know when it is up, presses keys through the QEMU monitor, and checks the result through the driver's verbose
output.

Checks:
  1. the driver code finds the USB device and sends the report, with the default settings
  2. the setup screen: breath, brightness Low, speed 3, zone 1 typed as hex 00ff00, then Save (to NVRAM)
  3. the driver then loads exactly those settings
  4. nvram=off ignores them
  5. the setup screen's "Remove saved" (R) deletes them again
  6. profiles: P saves the look as EFI/OC/RgbProfiles/Test1.cfg, the driver loads it with profile=Test1 (nvram=off),
     and D D in the setup screen deletes it again

Usage: tests/qemu_test.py BUILD_DIR [OVMF_CODE] [OVMF_VARS]
"""
import os, re, shutil, socket, subprocess, sys, tempfile, time

build = sys.argv[1]
code = sys.argv[2] if len(sys.argv) > 2 else "/usr/share/OVMF/OVMF_CODE_4M.fd"
vars_src = sys.argv[3] if len(sys.argv) > 3 else "/usr/share/OVMF/OVMF_VARS_4M.fd"

tmp = tempfile.mkdtemp()
esp = os.path.join(tmp, "esp")
os.mkdir(esp)
os.makedirs(os.path.join(esp, "EFI", "OC"))   # profiles live next to the OpenCore folder
for f in ("L5pRgbApp.efi", "L5pRgbSetup.efi", "L5pRgbTestDrv.efi"):
    shutil.copy(os.path.join(build, f), esp)
shutil.copy(vars_src, os.path.join(tmp, "vars.fd"))

T = "vid=0627 pid=0001"
script = [
    "fs0:",
    "echo ==1",
    f"L5pRgbApp.efi verbose {T}",
    "echo ==2",
    f"L5pRgbSetup.efi {T}",
    "echo ==3",
    f"L5pRgbApp.efi verbose {T}",
    "echo ==3t",
    "type fs0:\\EFI\\OC\\RgbProfiles\\Test1.cfg",
    "echo ==3p",
    f"L5pRgbApp.efi verbose {T} nvram=off profile=Test1",
    "echo ==4",
    f"L5pRgbApp.efi verbose {T} nvram=off",
    f"L5pRgbSetup.efi {T}",
    "echo ==5",
    f"L5pRgbApp.efi verbose {T}",
    "echo ==6",
    "ls fs0:\\EFI\\OC\\RgbProfiles",
    f"L5pRgbApp.efi verbose {T} nvram=off profile=Test1",
    "echo ==7",
    "load fs0:\\L5pRgbTestDrv.efi",
    "stall 3000000",
    "dmpstore -guid 7C3E5A21-4B8D-4F6A-9E2C-3D1B5A6C8F43 L5pTicks",
    "echo ==end",
    "reset -s",
]
with open(os.path.join(esp, "startup.nsh"), "w") as fh:
    fh.write("\r\n".join(script) + "\r\n")

serial = os.path.join(tmp, "serial.log")
sock = os.path.join(tmp, "mon.sock")
shot = os.path.join(tmp, "shot.ppm")
qemu = subprocess.Popen([
    "qemu-system-x86_64", "-machine", "q35", "-m", "512", "-display", "none", "-no-reboot", "-net", "none",
    "-serial", f"file:{serial}", "-monitor", f"unix:{sock},server,nowait",
    "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
    "-drive", f"if=pflash,format=raw,file={os.path.join(tmp, 'vars.fd')}",
    "-drive", f"file=fat:rw:{esp},format=raw,media=disk",
    "-device", "qemu-xhci", "-device", "usb-kbd",
])

mon = socket.socket(socket.AF_UNIX)
for _ in range(100):
    try:
        mon.connect(sock)
        break
    except OSError:
        time.sleep(0.2)


def log():
    with open(serial, "rb") as fh:
        return re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", fh.read().decode("latin-1"))


def fail(msg):
    print(log())
    qemu.kill()
    sys.exit(msg)


def gui_visible():
    """True while the setup screen is up: its dark background (0x1C1C1E) covers most of the screen."""
    if os.path.exists(shot):
        os.remove(shot)
    mon.sendall(f"screendump {shot}\n".encode())
    time.sleep(0.8)
    try:
        with open(shot, "rb") as fh:
            data = fh.read()
    except OSError:
        return False
    i = data.find(b"255\n")
    if i < 0:
        return False
    px = data[i + 4:]
    return px.count(bytes([0x1C, 0x1C, 0x1E])) > len(px) // 3 // 2


def wait_gui(timeout=120):
    end = time.time() + timeout
    while time.time() < end:
        if gui_visible():
            time.sleep(1)
            return
        time.sleep(0.5)
    fail("timed out waiting for the setup screen")


def wait_log(text, timeout=120):
    end = time.time() + timeout
    while time.time() < end:
        if text in log():
            time.sleep(0.5)
            return
        time.sleep(0.5)
    fail(f"timed out waiting for {text!r}")


def keys(*names):
    for k in names:
        mon.sendall(f"sendkey {k}\n".encode())
        time.sleep(0.45)


# Setup run 1: Effect -> Breath (the two rows below are Animated and Reactive, skipped); Brightness -> Low; Speed 2 -> 3; Zone -> Zone 1; Colour row, Enter, retype the hex.
wait_gui()
keys("right", "down", "down", "down", "left", "down", "right", "down", "right", "down", "ret")
keys(*["backspace"] * 6, "0", "0", "f", "f", "0", "0", "ret")
keys("p")
keys("shift-t", "e", "s", "t", "1", "ret")      # save this look as profile "Test1"
keys("s")

# Setup run 2: Remove saved (R); then Profile row, load Test1 (Right), delete it (D D); quit (Esc).
wait_log("==4")
wait_gui()
keys("r")
keys("down", "down", "down", "down", "down", "down", "right", "d", "d")
keys("esc")

wait_log("==end")
try:
    qemu.wait(timeout=60)
except subprocess.TimeoutExpired:
    qemu.kill()

out = log()
sections = dict(re.findall(r"^==(\w+)\r?\n(.*?)(?=^==|\Z)", out, re.S | re.M))


def expect(sec, text, present=True):
    ok = (text in sections.get(sec, "")) == present
    print(("ok  " if ok else "FAIL"), f"[{sec}]", ("has" if present else "lacks"), repr(text))
    return ok


DEFAULT = "effect static brightness 2 speed 2 zones ffffff,ffffff,ffffff,ffffff"
SAVED = "effect breath brightness 1 speed 3 zones 00ff00,ffffff,ffffff,ffffff"
PROFILE = SAVED
results = [
    expect("1", "0627:0001 if 00"),
    expect("1", DEFAULT),
    expect("3", "using settings saved by L5pRgbSetup"),
    expect("3", SAVED),
    expect("4", "using settings saved", present=False),
    expect("4", DEFAULT),
    expect("5", "using settings saved", present=False),
    expect("5", DEFAULT),
    expect("3t", "effect=breath"),
    expect("3t", "zones=00ff00,ffffff,ffffff,ffffff"),
    expect("3p", "loaded profile"),
    expect("3p", PROFILE),
    expect("3p", "using settings saved", present=False),
    expect("6", "Test1.cfg", present=False),
    expect("6", "profile not found"),
    expect("7", "animating until the OS starts"),
    expect("6", DEFAULT),
]
ticks = sections.get("7", "").count("failed, status")   # one line per frame sent
print(("ok  " if ticks >= 8 else "FAIL"), f"[7] resident driver kept sending frames ({ticks})")
results.append(ticks >= 8)
print(("ok  " if "end" in sections else "FAIL"), "[end] shell script finished")
results.append("end" in sections)
if not all(results) or os.environ.get("L5P_DEBUG"):
    print(out)
shutil.rmtree(tmp, ignore_errors=True)
sys.exit(0 if all(results) else 1)
