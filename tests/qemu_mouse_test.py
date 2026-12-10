#!/usr/bin/env python3
"""Click through the setup screen with a USB mouse in QEMU/OVMF.

OVMF has no mouse driver, so OpenCore's UsbMouseDxe.efi is loaded from the shell (it comes from an OpenCore release zip).
The test clicks a profile pill, the Breath and Low pills, the zone 2 block, a red swatch and "Save for boot", then
checks with the driver that exactly those settings were saved.

Usage: tests/qemu_mouse_test.py BUILD_DIR OPENCORE_ZIP [OVMF_CODE] [OVMF_VARS]
"""
import os, re, shutil, socket, subprocess, sys, tempfile, time, zipfile

build, oczip = sys.argv[1], sys.argv[2]
code = sys.argv[3] if len(sys.argv) > 3 else "/usr/share/OVMF/OVMF_CODE_4M.fd"
vars_src = sys.argv[4] if len(sys.argv) > 4 else "/usr/share/OVMF/OVMF_VARS_4M.fd"

tmp = tempfile.mkdtemp()
esp = os.path.join(tmp, "esp")
prof = os.path.join(esp, "EFI", "OC", "RgbProfiles")
os.makedirs(prof)
for f in ("L5pRgbApp.efi", "L5pRgbSetup.efi"):
    shutil.copy(os.path.join(build, f), esp)
with open(os.path.join(esp, "Mouse.efi"), "wb") as fh:
    fh.write(zipfile.ZipFile(oczip).read("X64/EFI/OC/Drivers/UsbMouseDxe.efi"))
shutil.copy(vars_src, os.path.join(tmp, "vars.fd"))
with open(os.path.join(prof, "Gaming.cfg"), "w") as fh:
    fh.write("effect=static\nbrightness=2\nzones=00ff00,00ff00,00ff00,00ff00\n")

T = "vid=0627 pid=0001"
script = ["fs0:", "load fs0:\\Mouse.efi", "echo ==1", f"L5pRgbSetup.efi {T}", "echo ==2",
          f"L5pRgbApp.efi verbose {T}", "echo ==end", "reset -s"]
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
    "-device", "qemu-xhci", "-device", "usb-kbd", "-device", "usb-mouse",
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


def cmd(c, wait=0.15):
    mon.sendall((c + "\n").encode())
    time.sleep(wait)


def fail(msg):
    print(log())
    qemu.kill()
    sys.exit(msg)


def pixels():
    if os.path.exists(shot):
        os.remove(shot)
    cmd(f"screendump {shot}", 0.8)
    try:
        with open(shot, "rb") as fh:
            d = fh.read()
    except OSError:
        return b""
    i = d.find(b"255\n")
    return d[i + 4:] if i >= 0 else b""


def gui_visible():
    px = pixels()
    return px.count(bytes([0x1C, 0x1C, 0x1E])) > len(px) // 3 // 2


end = time.time() + 120
while not gui_visible():
    if time.time() > end:
        fail("timed out waiting for the setup screen")
    time.sleep(0.5)
time.sleep(1.5)

pos = [640, 400]                       # the pointer starts mid-screen; UsbMouseDxe moves it 0.75 px per count


def moveto(x, y, steps=8):
    dx, dy = (x - pos[0]) * 4 // 3, (y - pos[1]) * 4 // 3
    for _ in range(steps):
        cmd(f"mouse_move {dx // steps} {dy // steps}", 0.2)
    pos[0] += (dx // steps * steps) * 3 // 4
    pos[1] += (dy // steps * steps) * 3 // 4
    time.sleep(0.5)


def click():
    cmd("mouse_button 1", 0.3)
    cmd("mouse_button 0", 0.3)
    time.sleep(0.8)


# 1280x800 layout (Effect, Animated and Reactive rows) at 1x: pill and button centres
moveto(362, 568); click()              # Profile row: the Gaming pill (green on all zones)
moveto(448, 302); click()              # Effect: Breath
moveto(358, 416); click()              # Brightness: Low
moveto(530, 208); click()              # the preview block of zone 2: edit that zone only
moveto(342, 530); click()              # Colour: red swatch
moveto(1012, 626); click()             # Save for boot

for _ in range(240):
    if "==end" in log():
        break
    time.sleep(0.5)
try:
    qemu.wait(timeout=60)
except subprocess.TimeoutExpired:
    qemu.kill()

out = log()
sec = dict(re.findall(r"^==(\w+)\r?\n(.*?)(?=^==|\Z)", out, re.S | re.M))
want = "effect breath brightness 1 speed 2 zones 00ff00,ff0000,00ff00,00ff00"
ok = want in sec.get("2", "") and "using settings saved" in sec.get("2", "")
print(("ok  " if ok else "FAIL"), "clicks: profile pill, Breath, Low, zone 2 block, red swatch, Save for boot")
if not ok:
    print(out)
shutil.rmtree(tmp, ignore_errors=True)
sys.exit(0 if ok else 1)
