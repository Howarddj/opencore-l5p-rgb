l5prgbd for Linux
=================

What it is
  A small background program that keeps your Legion keyboard's RGB effect going after the OS starts.
  The EFI driver (L5pRgbDxe.efi) sets the effect while the computer boots and stops when Linux starts;
  l5prgbd takes over from there with the same effects and the same look you saved with
  "Save for boot" in L5pRgbSetup (it reads it back from the firmware's NVRAM).

Install (one command, needs sudo)
  sudo ./install.sh

Where it installs
  /usr/local/bin/l5prgbd                 the program
  /etc/systemd/system/l5prgbd.service    systemd service, enabled and started now and at every boot
  /etc/udev/rules.d/99-l5prgb.rules      lets it open the keyboard's hidraw device
  /etc/default/l5prgbd                   your options (created once, never overwritten)
  If the hidapi library is missing it is installed with your package manager (pacman, apt, dnf or zypper).
  Nothing is written to the EFI partition.

Options
  Edit /etc/default/l5prgbd, e.g.  L5PRGBD_ARGS="effect=rainbow speed=2"  then  sudo systemctl restart l5prgbd

Check / remove
  systemctl status l5prgbd
  sudo ./install.sh --uninstall          (keeps /etc/default/l5prgbd)
  ./install.sh --dry-run                 shows what it would do without changing anything
