# isoU

isoU is a Wii U homebrew launcher for GameCube games through the Nintendont
Forwarder. Install the forwarder on the Wii U menu, then launch isoU and press
A on a game to start it.

Games are scanned from both SD (`sd:/games/`) and USB (`usb:/games/`). Place
ISO, GCM, or CISO files in either folder, for example:

```text
sd:/games/Metroid Prime/game.iso
usb:/games/Wind Waker.iso
```

Extracted games are also detected when their directory contains `sys/boot.bin`.
isoU writes Nintendont's autoboot configuration for the selected game and
selects USB mode when that game is stored on USB.
