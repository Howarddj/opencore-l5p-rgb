#!/usr/bin/env python3
"""Boot OVMF in QEMU and exercise both binaries from the UEFI Shell.

QEMU's emulated USB keyboard (0627:0001) stands in for the Legion controller
via vid=/pid= overrides; it rejects the feature report, which is expected.

Checks:
  1. driver code finds the USB device and sends the report
  2. L5pRgbSetup changes settings with key presses and saves them to NVRAM
  3. the driver then loads the saved settings
  4. nvram=off ignores them
  5. "Remove saved settings" deletes them again

Usage: tests/qemu_test.py BUILD_DIR [OVMF_CODE] [OVMF_VARS]
"""
import os, re, shutil, socket, subprocess, sys, tempfile, time

build = sys.argv[1]
code = sys.argv[2] if len(sys.argv) > 2 else "/usr/share/OVMF/OVMF_CODE_4M.fd"
vars_src = sys.argv[3] if len(sys.argv) > 3 else "/usr/share/OVMF/OVMF_VARS_4M.fd"

tmp = tempfile.mkdtemp()
esp = os.path.join(tmp, "esp")
os.mkdir(esp)
for f in ("L5pRgbApp.efi", "L5pRgbSetup.efi"):
    shutil.copy(os.path.join(build, f), esp)
shutil.copy(vars_src, os.path.join(tmp, "vars.fd"))

T = "vid=0627 pid=0001"
script = [
    "fs0:",
    "echo ==1",
    f"L5pRgbApp.efi verbose {T}",
    f"L5pRgbSetup.efi {T}",
    "echo ==3",
    f"L5pRgbApp.efi verbose {T}",
    "echo ==4",
    f"L5pRgbApp.efi verbose {T} nvram=off",
    f"L5pRgbSetup.efi {T}",
    "echo ==5",
    f"L5pRgbApp.efi verbose {T}",
    "echo ==end",
    "reset -s",
]
with open(os.path.join(esp, "startup.nsh"), "w") as fh:
    fh.write("\r\n".join(script) + "\r\n")

serial = os.path.join(tmp, "serial.log")
sock = os.path.join(tmp, "mon.sock")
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


def wait_for(text, after=None, timeout=90):
    end = time.time() + timeout
    while time.time() < end:
        out = log()
        if after is not None:
            i = out.find(after)
            out = out[i:] if i >= 0 else ""
        if text in out:
            time.sleep(1)
            return
        time.sleep(0.5)
    print(log())
    sys.exit(f"timed out waiting for {text!r}")


def keys(*names):
    for k in names:
        mon.sendall(f"sendkey {k}\n".encode())
        time.sleep(0.35)


# First Setup run: breath, brightness 1, zone 1 = 00ff00, save.
wait_for("L5pRgb Setup")
keys("right", "down", "right", "down", "down", "down", "ret", "0", "0", "f", "f", "0", "0", "ret", "s")
# Second Setup run: go to "Remove saved settings" (9 rows down), remove, exit.
wait_for("L5pRgb Setup", after="\n==4")
time.sleep(1)
keys(*["down"] * 9, "ret")
wait_for("Removed.")
keys("esc")

try:
    qemu.wait(timeout=90)
except subprocess.TimeoutExpired:
    qemu.kill()

out = log()
sections = dict(re.findall(r"^==(\w+)\r?\n(.*?)(?=^==|\Z)", out, re.S | re.M))


def expect(sec, text, present=True):
    body = sections.get(sec, "")
    ok = (text in body) == present
    print(("ok  " if ok else "FAIL"), f"[{sec}]", ("has" if present else "lacks"), repr(text))
    return ok


results = [
    expect("1", "0627:0001 if 00"),
    expect("1", "effect static"),
    expect("1", "Saved. These settings"),  # Setup runs inside section 1
    expect("3", "using settings saved by L5pRgbSetup"),
    expect("3", "effect breath"),
    expect("4", "using settings saved", present=False),
    expect("4", "effect static"),
    expect("4", "Removed."),               # second Setup runs inside section 4
    expect("5", "using settings saved", present=False),
]
print(("ok  " if "end" in sections else "FAIL"), "[end] shell script finished")
results.append("end" in sections)
shutil.rmtree(tmp, ignore_errors=True)
sys.exit(0 if all(results) else 1)
