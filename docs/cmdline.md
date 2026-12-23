<!-- SPDX-License-Identifier: MPL-2.0 -->
# cmdline.txt: every setting

For this fork of Aurora68, based on release 0.23.1, 23 December 2026. Checked against the kernel's source.
Upstream's longer notes on many of these settings, with their history, are in [guide.md](guide.md).

**Contents**

1. [How the file works](#1-how-the-file-works)
2. [Ready-made lines](#2-ready-made-lines)
3. [The settings most people need](#3-the-settings-most-people-need)
4. [Machine](#4-machine): board, memory, processor, input, start-up
5. [Screen and HDMI](#5-screen-and-hdmi)
6. [Sound](#6-sound)
7. [Disks and SCSI](#7-disks-and-scsi)
8. [Floppy drive](#8-floppy-drive)
9. [Network, WiFi and Bluetooth](#9-network-wifi-and-bluetooth)
10. [Remote control, and Setup and Recovery](#10-remote-control-and-setup-and-recovery)
11. [Video decoder card](#11-video-decoder-card)
12. [Finding a fault](#12-finding-a-fault)
13. [A/UX and Linux](#13-aux-and-linux)
14. [Power Macintosh mode](#14-power-macintosh-mode)
15. [Settings to leave alone](#15-settings-to-leave-alone)
16. [What this fork adds](#16-what-this-fork-adds)

---

## 1. How the file works

`cmdline.txt` is a plain text file in the root of the Pi's SD card. The kernel reads it once, at each start.

- **One line only.** Put a space between settings. The order does not matter.
- **Settings are written `name=value`**, with no space around the `=`.
- **Write names and values in lower case**, as shown here, except names of files, networks and devices.
- **Do not give a setting twice.** Only the first one is used; for most settings the log says which was ignored. `scsi.cd` and
  `scsi.disk` are the exceptions: they may be repeated.
- **Spaces.** A WiFi name or password with a space goes in double quotes: `wifi.ssid="My Network"`. Settings that start with
  `mac.` cannot take a space even in quotes (except `mac.linuxargs`), so give disk images names without spaces.
- **To turn a setting off, delete it.** Its default comes back at the next start.
- **An unknown or misspelled name does nothing.** If a setting seems to have no effect, check its spelling first.

### Three ways to change it

| Way | Notes |
|---|---|
| Edit the file on a computer | Use a plain text editor. Keep a copy of a line that works |
| Setup and Recovery, Options tab | From a phone or computer. Checks each value and keeps the line before in `cmdline.bak` |
| Aurora68's control panels on the Mac | Mouse, Display, Accelerator and Wi-Fi settings, while the Mac runs |

### Other files that can win over it

| File on the card | What it does |
|---|---|
| `aurora68-accel.txt` | Written by the Aurora68 Accelerator panel. Wins over `mac.accel` and `mac.drive` |
| `aurora68-classic.txt` | Classic mode. While it is on, it replaces the memory, processor speed and several other settings |
| `debug-once.txt` | Debug settings for the next start only, set from the Diagnostics tab |
| `config.txt`, `aurora68-display.txt` | The Pi's own settings, including the HDMI mode. Not part of this guide |

---

## 2. Ready-made lines

Copy one, then add what you need. All of it goes on one line.

The words `enable_cache` and `debug` come from Emu68, on which Aurora68 is built. This kernel's source no longer reads them, so
they do nothing, but they are harmless and every shipped line has them.

**Macintosh SE** (as shipped)

```
enable_cache debug mac.board=se bt.pair=1 mac.console=hdmi
```

**Macintosh Plus**

```
enable_cache debug mac.board=plus
```

**Macintosh 512Ke with a board that adds a SCSI chip**

```
enable_cache debug mac.board=512ke-scsi
```

**Macintosh 512Ke, no SCSI controller**

```
enable_cache debug mac.board=512ke
```

**A Pi alone, no Macintosh** (the "solo" board: HDMI, USB keyboard and mouse)

```
enable_cache debug mac.board=solo
```

**With WiFi** (add to any of the above)

```
wifi.ssid=NETWORK wifi.psk=PASSWORD wifi.country=GB
```

**First start of a new board.** Keeps the kernel's messages on HDMI and leaves the radios off, so there is less to go wrong:

```
enable_cache debug mac.board=512ke-scsi mac.console=hdmi wifi=off bt=off
```

---

## 3. The settings most people need

| I want to... | Setting |
|---|---|
| Say which Mac this is | `mac.board=se`, `plus`, `512ke-scsi`, `512ke`, `512k`, `128k`, `solo` |
| Give the Mac less or more memory | `mac.ram=32` |
| Choose the disk image to start from | `mac.image=System.hda` |
| Start from the card, not from a SCSI disk | `mac.boot=image` |
| Start from a SCSI disk or a BlueSCSI | Nothing to add; `mac.boot=scsi` to insist |
| See the kernel's messages on HDMI | `mac.console=hdmi` |
| Show the Mac's own screen on HDMI | `mac.hdmi=mirror` |
| Join WiFi | `wifi.ssid=` `wifi.psk=` `wifi.country=` |
| Pair a Bluetooth keyboard or mouse | `bt.pair=1` |
| Make Alt the Command key on a PC keyboard | `mac.altcmd=1` |
| Slow the Mac down for old games | `mac.accel=se` |
| Repair a card from a phone | `mac.recovery=1` |

---

## 4. Machine

In all the tables, **Default** is what happens when the setting is not given. **"Compact Macs"** means `se`, `plus`,
`512ke`, `512ke-scsi`, `512k` and `128k`. **"Plus family"** means the same list without `se`. A setting with no board named
works on all of them.

### Which Macintosh

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.board` | see below | a test machine | Which logic board the Pi is in. **Always give it** |

| `mac.board=` | Use it for | SCSI |
|---|---|---|
| `se` | Macintosh SE | The SE's own chip |
| `plus` | Macintosh Plus | The Plus's own chip |
| `512ke-scsi` | Macintosh 512Ke with a board that adds a SCSI chip. Only in this fork | The added chip |
| `512ke` | Macintosh 512Ke with no SCSI chip | None |
| `512k` | Macintosh 512K | None |
| `128k` | Macintosh 128K | None |
| `solo` | A Pi with no Macintosh | Disk images only |

Do not use `512ke-scsi` when the SCSI parts are not fitted.

### Memory

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.ram` | a number, in MB | up to 128 | The memory the Mac sees. It is the Pi's memory, not the Mac's own chips |
| `mac.seram` | `1`, `2`, `2.5`, `4` | `4` | `se`, `plus`. How much memory is really fitted in the Mac, in MB. Its screen and sound live at the top of it, so **a wrong value gives a wrong picture**. The 512Ke, 512K and 128K need no setting |

### Processor and maths

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.fpu` | `exact` (or `on`), `double`, `none` | `exact` | The maths chip. `exact` is a 68882; `double` is faster but less precise; `none` is like a real compact Mac |
| `mac.sane` | `rom`, `se` | depends on `mac.fpu` | Which of Apple's maths packages to use. Rarely needed |
| `mac.serom` | a file name | none | All but `se`. A Macintosh SE ROM image on the card, to take the maths package from |
| `mac.mmu` | `full` | off | Full memory management, for System 7's virtual memory, A/UX and Linux. Experimental and slower |
| `mac.accel` | see below | `off` | Slows the Mac to the speed of a period machine |
| `mac.accel.mhz` | a number, such as `40` | the card's own | With `mac.accel`: the clock in MHz, for cards sold in several speeds |
| `mac.accel.scale` | `10` to `1000` | `100` | With `mac.accel`: fine adjustment, in percent |
| `mac.native` | `off` | on | `off` stops Mac programs from running code directly on the Pi |
| `mac.native.limit` | a number, in ms | `2000` | The longest such code may run. `0`: no limit |

| `mac.accel=` | Speed of |
|---|---|
| `off` | The Pi, at full speed |
| `se` | A real SE, 68000 at 8 MHz |
| `mercury`, `performer`, `marathon` | 68030 cards at 16 MHz |
| `se30` | An SE/30, 68030 with 68882 at 16 MHz |
| `bolle`, `transwarp` | 68030 cards at 25 MHz |
| `gemini`, `powercache` | 68030 cards at 33 MHz |
| `quik30` | 68030 card at 40 MHz |
| `vandal` | 68030 card at 50 MHz |

These cards had no maths chip, so `mac.accel` also sets `mac.fpu=none` (`se30` keeps it). Add `mac.fpu=exact` to have one.

### USB and Bluetooth keyboard and mouse

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.altcmd` | `1` | off | Swaps Alt and Windows on a PC keyboard, so the key beside the space bar is Command |
| `mac.rightbutton` | `cmd`, `ctrl`, `none` | `cmd` | What a right click adds: Command, Control or nothing |
| `mac.pointer` | `modern`, `classic` | `modern` | `modern` moves like today's computers; `classic` is one step, one pixel |
| `mac.pointerspeed` | up to `400` | `100` | Pointer speed in percent, with `modern` |
| `mac.pointeraccel` | `0` to `300` | `100` | How much faster quick movements go, in percent |
| `mac.pointerdrag` | a number, in pixels | `4` | How far a held click may move before it becomes a drag |
| `mac.wheel` | `arrows`, `pages`, `off` | `arrows` | What the scroll wheel types. Works with Bluetooth mice only on a Pi 3 |
| `mac.wheellines` | up to `10` | `3` | Arrow presses for each wheel step |
| `mac.wheeldir` | `natural` | normal | Turns the wheel's direction round |
| `usb` | `off`, `pio` | on | `off` leaves USB alone; `pio` is a slower way, for a device that misbehaves |

### The Mac's own keyboard and mouse

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.pluskbd` | `on`, `off` | `on` | Plus family. `off`: the Mac's own keyboard is not read |
| `mac.plusmouse` | a number | `2000` | Plus family. How many times a second the Mac's own mouse is read. `0`: off |
| `mac.plusdebounce` | `0`, `1` | `1` | Plus family. `0` stops the filtering of a noisy mouse |
| `mac.plusjitter` | `0`, `1` | `1` | Plus family. `0` reads the mouse at a fixed rate |
| `mac.plusdcd` | `keep` | off | Plus family. For fault-finding on the serial chip that also carries the mouse |
| `mac.adb` | `auto`, `virtual`, `off` | `auto` | `se`, `solo`. USB and Bluetooth devices shown to the Mac as ADB ones. On `solo` this is what makes them work before the System starts |
| `mac.adbspeed` | a number | `50` | That mouse's speed, in percent |

### Start-up, clock and power

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.bootcount` | a number, `off` | `3` | After this many starts in a row that never reach the Finder, the next one is Setup and Recovery |
| `mac.sepram` | `chip` | the kernel helps | `se`. If the Mac's clock chip is dead, the kernel stands in for it. `chip` stops that |
| `mac.appletalk` | `1` | off | `solo`. AppleTalk on from the first start |
| `mac.pram8a` | `keep`, `once` | see text | The 24-bit or 32-bit addressing choice. `solo` keeps what the Mac sets; `once` makes 24-bit last a single start. Elsewhere 32-bit is kept on above 8 MB, unless `keep` is given |
| `mac.power` | `off` | on | `off` stops the low-voltage and overheating warnings in the log |
| `mac.sensors` | `off` | on | `off` stops the temperature and clock readings in Aurora68 Status |

---

## 5. Screen and HDMI

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.console` | `splash`, `boot`, `hdmi` | `splash` | What HDMI shows: the logo, then the Mac; the kernel's messages, then the Mac; or messages all the time, never the Mac |
| `mac.hdmi` | `screen`, `mirror`, `log` | `screen` | Compact Macs. A second screen, a copy of the Mac's screen, or the messages. Without the right declaration ROM file on the card, `screen` acts as `mirror` |
| `mac.screen` | such as `1024x768` | the monitor's mode | The size of the HDMI picture. 512x342 to 4096x2560 |
| `mac.vcdepth` | `16`, `32` | `16` | Compact Macs. `32` asks for a full-colour HDMI buffer |
| `mac.vcswap` | `0`, `1` | automatic | Use `1` if red and blue are swapped |
| `mac.displaywait` | a number, in seconds | `300` | A new HDMI mode goes back to the old one if you do not confirm it in time. `0`: wait for ever |
| `mac.hdmiclock` | a number, in MHz | `162` | The limit used to judge which monitor modes are possible. `162` suits a Pi 3 |
| `mac.edgejump` | `on`, `off` | `on` | With two screens: `off` lets the pointer cross only where they touch |
| `mac.screencheck` | `on`, `blind`, `off` | `on` (SE), `blind` (Plus family) | Compact Macs. How the Mac's own picture is kept right: read back and repaired, written again without reading, or written once |

---

## 6. Sound

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.audio` | `hdmi`, `jack`, `off` | `hdmi` | Where the Pi plays the sound. The Mac's own speaker is separate |
| `mac.audiorate` | `48000`, `44100` | `48000` | The sample rate |
| `mac.sndcard` | `on`, `off` | `on` | `off` removes the 16-bit stereo sound card |
| `mac.sesound` | `on`, `off` | `on` | Compact Macs. `off` silences the Mac's own speaker |
| `mac.sestream` | `on`, `off` | `off` | Compact Macs. `on` also plays Aurora68 Play's music on the Mac's own speaker |
| `mac.sndvbl` | a number | automatic | Compact Macs. Sound timing. Leave it alone |
| `mac.audiotest` | a number, `card` | none | Plays a test tone for that many seconds at start |

---

## 7. Disks and SCSI

### Starting up, and disk images on the card

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.boot` | `auto`, `image`, `scsi`, `cd` | `auto` | `auto`: SCSI disk first, then the card's image. `image`: the card's image first. `scsi`: only as the Startup Disk panel says. `cd`: the virtual CD-ROM. A floppy with a System always wins |
| `mac.image` | names, with commas; `off` | all, up to four | Which disk images to use. Files ending in `.hda`, `.img`, `.image`, `.hfv` or `.dsk` |
| `mac.imagemode` | `auto`, `ram`, `card` | `auto` | Whether an image is loaded into memory or read from the card as needed. `auto` loads those up to 256 MB that fit |
| `mac.imagecache` | `1` to `128` | `16` | Memory in MB used to speed up images read from the card |
| `mac.disks` | `scsi` | mixed | `solo`. All images appear as SCSI disks |
| `mac.drive` | `pi`, `sc20`, `prodrive40`, `prodrive80` | `pi` | Slows disk images to the pace of a period hard disk |
| `mac.drive.scale` | `10` to `1000` | `100` | With `mac.drive`: its times, in percent |
| `mac.drive.bus` | a number, in KB/s | the Mac's own | With `mac.drive`: the SCSI speed |

### The SD card, USB sticks and shared files

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.card` | `ro`, `off` | read and write | The Pi's SD card. `ro`: **nothing is saved, including changes to disk images**. `off`: not used at all |
| `mac.container` | a file name | `aurora68.cpio` | The file that holds the ROM and the Pi's firmware |
| `mac.cardrom` | `off` | on | `off` ignores declaration ROM files loose on the card and uses those in the container |
| `mac.usbdisk` | `on`, `all`, `off` | `on` | USB sticks. `on`: those in Mac format. `all`: every stick; the Finder may offer to erase one it cannot read |
| `mac.usbview` | `on`, `off` | `on` | `off` hides the loose files of a FAT32 or exFAT stick and shows only its disk images |
| `mac.exchange` | a folder name, `off` | `Mac Exchange` | The folder on the card that the Mac sees as a locked disk |

### The real SCSI chip

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.sescsi` | `auto`, `real`, `empty` | `auto` | `se`, `512ke-scsi`; the kernel also takes it on `plus`. `auto` checks the bus before the Mac starts and treats it as empty if nothing is connected or it has no terminator. `real` always uses the chip. `empty` never does |
| `mac.sescsiwait` | `1` to `1000`, in ms | `250` | `se`, `plus`, `512ke-scsi`. How long to wait for a SCSI disk to answer |

### Virtual SCSI devices

These come from image files on the card, and work also on Macs with no SCSI chip.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `scsi.cd` | `NAME` or `NAME:ID` | none | A CD-ROM drive holding a CD image. SCSI ID 3 unless given. `empty`: a drive with no CD |
| `scsi.disk` | `NAME:ID` | none | A hard disk from an image file, saved back to the card. Use an ID no real disk has |
| `scsi.probe` | `off` | on | `off` skips the check for a real disk with the same ID |
| `scsi.cdblock` | `512`, `2048` | `512` | The CD's block size. `512` lets a CD start the Mac |
| `scsi.cdvendor`, `scsi.cdproduct`, `scsi.cdrev` | text without spaces | AppleCD 300 | The names the CD drive reports |
| `scsi.hdvendor`, `scsi.hdproduct` | text without spaces | Aurora68's | The names the virtual disks report |

Example: `scsi.cd=System7.iso:3 scsi.disk=Work.hda:4`

---

## 8. Floppy drive

The defaults suit a Mac in good order. Change these only if the floppy drive gives trouble.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.sedrive` | `auto`, `0`, `1` | `auto` | `se`. Which internal connector the drive is on: `1` lower, `0` upper |
| `mac.floppyspeed` | `on`, `off`, `+N`, `-N` | `on` for `128k` and `512k` | The motor speed of a 400K drive. `+N` or `-N` nudges it |
| `mac.floppywait` | up to `4000` | `1500` | With a 400K drive: the wait after a speed change, in tenths of a millisecond |
| `mac.iwmgap` | a number, in ns; `0` | `1200` (SE), `2000` (others) | Compact Macs. A short pause that stops one byte being read twice. `0` turns it off |
| `mac.iwmmode` | `keep` | corrected | Plus family. `keep` leaves the ROM's own mode, which **reads no floppies** on these Macs |
| `mac.iwmprewarm` | `off` | on | `se`. `off` stops preparing the floppy code before the start |
| `mac.iwmnowait` | `off` | on | `se`. `off` makes the Mac wait for each byte written |
| `mac.iwmsound` | a number, in microseconds | `0` | Gives the floppy priority over the speaker. The sound may crackle |
| `mac.sevia15` | `wire` | cached | `se`. `wire` sends every access to the real chip while the floppy runs |

---

## 9. Network, WiFi and Bluetooth

### WiFi

| Setting | Values | Default | What it does |
|---|---|---|---|
| `wifi.ssid` | the network's name | none | The network to join |
| `wifi.psk` | the password | none | Its password. **It is stored as plain text on the card** |
| `wifi.country` | two capital letters | the chip's own | Your country, such as `GB`, `DE` or `US`. `XX` is ignored |
| `wifi` | `on`, `off` | `on` | `off` leaves the WiFi chip off |
| `wifi.roam` | `auto`, `on`, `off` | `auto` | Moving between access points of the same network |
| `wifi.minrssi` | such as `-80` | `-80` | The weakest signal accepted while a better one is near, in dBm |
| `wifi.sdclock` | a number, in Hz | `25000000` | The speed of the link to the chip. For a chip that misbehaves |

A Pi 3B and a Zero 2 W use 2.4 GHz only. A 3A+ and a 3B+ also use 5 GHz.

### Wired network

| Setting | Values | Default | What it does |
|---|---|---|---|
| `eth` | `usb`, `on`, `off` | automatic | `usb`: a USB network adapter (3A+, Zero 2 W). `off` also removes the wired card from the Mac, so programs that take the first card find WiFi |
| `net.oui` | `off` | on | `off` keeps the Pi's own hardware addresses |

### Bluetooth

| Setting | Values | Default | What it does |
|---|---|---|---|
| `bt` | `on`, `off` | `on` | `off` leaves the Bluetooth chip off |
| `bt.pair` | `1` or a name | off | Pairs the first keyboard or mouse found in pairing mode, or only one whose name contains this text |
| `bt.dev` | as printed in the log | none | A paired device. Usually not needed: pairings are kept in `pairings.txt` on the card. **It contains the pairing key, so keep it private** |
| `bt.scan` | `auto`, `fast`, `slow`, `off` | `auto` | How hard to look for a device that is away. On a Pi 3B less scanning leaves more room for WiFi |
| `bt.lefloor` | a number, in ms; `0` | `15` | How often a Bluetooth LE device may report while WiFi is busy. `0`: as the device asks |
| `bt.fwbaud` | a number | `921600` | The speed at which the chip is loaded. `115200` is the older, slower way |

---

## 10. Remote control, and Setup and Recovery

### Remote control

Shows the Mac's screen in a browser and takes clicks and keys. **The token crosses your network without encryption**, so use a
word you use nowhere else.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `remote` | `on`, `off` | `off` | Turns it on. It also needs a token |
| `remote.token` | 8 characters or more | none | The password for it. Required |
| `remote.name` | a name | `aurora68-pi` | Its address on the network, `NAME.local` |
| `remote.link` | `wired`, `wifi` | automatic | Which network it uses |
| `remote.ip` | `A.B.C.D/24,ROUTER` | by DHCP | A fixed address |
| `remote.wifi` | `own` | shared | On WiFi: an address of its own instead of the Mac's with port 8068 |
| `remote.mac` | `XX:XX:XX:XX:XX:XX` | made up | Its hardware address on the wired port |
| `remote.any` | `1` | local only | **Answers requests from outside your local network. Not recommended** |

Example: `remote=on remote.token=YOURTOKEN`

### Setup and Recovery

The page for repairing a card and changing settings when the Mac will not start.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.recovery` | `1` | off | Starts in Setup and Recovery instead of the Mac. "Restart normally" takes it out again |
| `recovery.ap` | `on`, `off` | `off` | Starts it as a WiFi network of its own, for a phone |
| `recovery.apsec` | `wpa2`, `open` | the best available | That network's security. With `open`, the PIN still guards the page |
| `recovery.apchannel` | `1` to `13` | `6` | That network's channel |

---

## 11. Video decoder card

It plays films and music videos for QuickTime and Aurora68's own programs.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.video` | `on`, `off` | `on` | `off` removes the card |
| `mac.vdecode` | `on`, `off` | `on` | `off`: the card is there but QuickTime decodes by itself |
| `mac.vbuffer` | `0` to `32`, in MB | `8` | Memory kept for a film played over the network |
| `mac.vprefill` | such as `3,2` | `3,2` | Seconds stored before it starts, and before it goes on after a pause |

---

## 12. Finding a fault

**Most useful first:** `mac.console=hdmi` (messages on the monitor), then `mac.buscheck=1` (tests the board), then
`mac.synclog=1` with `mac.logsave=10` (a log that survives a crash). Remove them afterwards.

### The log

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.logsave` | a number, in seconds; `0` | `30` (compact Macs), `0` (`solo`) | How often the log is saved to `aurora68.log` on the card. `0`: never |
| `mac.synclog` | `1` | off | Sends every message before going on. Slower, but nothing is lost in a crash |

### Tests of the board

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.buscheck` | `1`, `loop` | off | Compact Macs. **Tests the bus between the Pi and the Mac instead of starting it.** Result on the screen and in `buscheck.txt`. `loop` repeats it |
| `mac.jtag` | `on`, `off` | `on` | Compact Macs. `off` does not read the CPLD's firmware ID at the start |
| `mac.cpldclk` | `100` | 200 MHz | Compact Macs. Only for a CPLD file made for 100 MHz: that clock, and longer strobes from the Pi. **Leave it out for MacPi SE and the usual PiStorm files.** Only in this fork |

A good first test of a new board, here in an SE: `enable_cache debug mac.board=se mac.console=hdmi mac.buscheck=1`

### Traces

Each logs the first N events; 200 is a good number.

| Setting | Boards | What it logs |
|---|---|---|
| `mac.scsitrace` | `se`, `plus`, `512ke-scsi` | Accesses to the SCSI chip |
| `scsi.trace` | all but the test machine | Commands to virtual SCSI devices |
| `mac.setrace` | compact Macs | Accesses to the Mac's chips. `200,VIA` or `200,SCC` for one chip |
| `mac.bustrace` | compact Macs | Every bus cycle |
| `mac.buswait` | compact Macs | With `1`: how long the processor waited for the bus |
| `mac.inputtrace` | all | Keyboard and mouse events. **It records what is typed** |
| `mac.adbtrace` | `se`, `solo` | The ADB keyboard and mouse made from USB or Bluetooth ones |
| `mac.plustrace` | Plus family | The Mac's keyboard and mouse |
| `mac.pluskeylog` | Plus family | Bytes from the Mac's own keyboard. **It records what is typed** |
| `mac.solotrace` | `solo` | SCSI and ADB commands |
| `mac.fstrace` | all | `on`: file activity on floppies. `all`: every disk but the startup one |
| `mac.vframelog` | all | With `1`: every picture the video card decodes |
| `usb.trace` | all | `1`: failed USB transfers. `2`: also a keyboard test |

### For kernel developers

These slow the Mac or fill the log.

| Setting | Values | What it does |
|---|---|---|
| `mac.peek` | `ADDRESS,LENGTH` | Prints Mac memory every few seconds, 512 bytes at most. Addresses here and below are hexadecimal, the length is not |
| `mac.pcwatch` | `ADDRESS` | Logs the way the program came when it first reaches this address |
| `mac.pctrail` | seconds | The same, this many seconds after the start |
| `mac.watchpc` | up to four addresses | Logs writes made by the code at these addresses |
| `mac.watchpage` | `ADDRESS` | With `mac.mmu=full`: logs writes to one page of memory |
| `mac.watchtraps` | `1` | Reports odd writes to the system's trap tables |
| `mac.jitcheck` | `1` | Checks all code each time it runs. For programs that change their own code |
| `mac.dbfslow` | `0` to `8` | Slows timing loops. Default `1` |
| `mac.dbg` | `LOW,HIGH` | Logs how the code between two addresses is translated |
| `mac.mmutlb` | `flush` | With `mac.mmu=full`: a slow check for memory-management faults |
| `mac.sccirq` | `on`, `off` | `se`. Blocks the serial chip's interrupt. **Mac OS stops at "Welcome" with it** |
| `mac.xpram` | `ADDRESS:BYTES` | `solo`. Presets parameter RAM |

---

## 13. A/UX and Linux

Both are experimental and need `mac.mmu=full`.

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.auxnet` | `on`, `off`, or a slot: `a`, `c`, `d`, `e` | `off` | A network card for A/UX. Mac OS does not use it |
| `mac.auxnettrace` | a number | off | Logs its first N accesses |
| `mac.irqguard` | `on`, `off` | `on` | `se`. Stops an interrupt that A/UX leaves unanswered from hanging it |
| `mac.linux` | a file name, `vmlinux` | off | `se`, `solo`. Starts this Linux kernel instead of the Mac. Remove it to go back |
| `mac.linuxargs` | text in double quotes | `root=/dev/sda rw console=tty0` | Linux's own command line |
| `mac.linuxdisk` | a file name, `off` | the first `scsi.disk` | The image Linux uses as its fast disk |
| `mac.linuxinitrd` | a file name | none | An initramfs to load with the kernel |
| `mac.linuxscreen` | `se`, `hdmi` | `se` | Which screen Linux uses |
| `mac.linuxdepth` | such as `16` | `16` | Its colour depth on HDMI |
| `mac.linuxlogo` | `on` | off | The penguin at the start |

---

## 14. Power Macintosh mode

`mac.cpu=ppc` starts a Power Macintosh G3 instead of a 68k Mac. It works only with `mac.board=se` or `mac.board=solo`, **not on
a Plus or a 512Ke**, and needs its own files on the card (`release/ppc/READ-ME-FIRST.txt`). These settings then apply:

| Setting | Values | Default | What it does |
|---|---|---|---|
| `mac.cpu` | `ppc` | 68k | Turns the mode on |
| `mac.ram` | sums of 8, 16, 32, 64, 128, 256 | the most possible | Memory in MB, 768 at most |
| `mac.jit` | `on`, `check` | off | `on`: several times faster. `check`: a very slow test |
| `mac.jitmb` | `1` to `96` | `64` | Memory in MB for `mac.jit` |
| `mac.hd` | a file name, `off` | the first image | The hard disk |
| `mac.cd` | a file name, `off` | the first CD image | The CD-ROM |
| `mac.sescreen` | `pan`, `crop`, `scale`, `off` | `pan` | How the picture is fitted to the SE's small screen |
| `mac.sedither` | `pattern` | plain | Greys on the SE's screen as a fine pattern |
| `mac.seadb` | `off` | on | Leaves the SE's keyboard and mouse alone |
| `mac.display` | `card`, `ati`, `off` | by board | Which display card the Mac sees |
| `mac.display2` | `off` | on | `se`. No second screen on HDMI |
| `mac.hdmiscale` | `stretch` | keeps the shape | Fills the monitor |
| `mac.vram` | `1`, `2`, `4`, `8` | `4` | Video memory in MB |
| `mac.monitor` | two hexadecimal numbers | automatic | The monitor type the Mac is told of |
| `mac.of` | `NAME=VALUE` | none | Sets an Open Firmware variable. May be repeated |
| `mac.nvram` | `off` | saved | Settings are not saved to the card |
| `mac.clock` | seconds since 1904 | the last saved time | The time at the start |
| `mac.ips` | a number | measured | The machine's speed, in millions of instructions a second |
| `mac.hdlog`, `mac.scsilog`, `mac.meshlog` | a number | off | Log the first N disk or SCSI accesses |

---

## 15. Settings to leave alone

You may meet these in the source or in upstream's notes. **Do not put them on a real card.**

- **Only for the simulator** (they need QEMU, or fake a fault or a device):
  `mac.audiodump`, `mac.btsim`, `mac.btsimkeys`, `mac.busfault`, `mac.cardearly`, `mac.cardfail`, `mac.cardslow`,
  `mac.cardstall`, `mac.cardtest`, `mac.deaduart`, `mac.declrom`, `mac.disk0`, `mac.disk1`, `mac.edidtest`, `mac.fataltest`,
  `mac.hdmisim`, `mac.inputabout`, `mac.inputadb`, `mac.inputclick`, `mac.inputdrag`, `mac.inputedge`, `mac.inputhold`,
  `mac.inputmods`, `mac.inputright`, `mac.inputtest`, `mac.inputtype`, `mac.inputwifi`, `mac.mboxstress`, `mac.net`,
  `mac.netdown`, `mac.ramdump`, `mac.recoverypin`, `mac.recoveryscreen`, `mac.remotefile`, `mac.resetsim`, `mac.rtcsim`,
  `mac.scsi0` to `mac.scsi6`, `mac.sefloat`, `mac.selinefault`, `mac.semihost`, `mac.sensorsim`, `mac.sepa4`,
  `mac.slotstorm`, `mac.switchsim`, `mac.tz`, `mac.usertrace`, `mac.vcslow`, `mac.videorate`, `mac.videotest`,
  `mac.wifinet`, `mac.wifisim`, `mac.wifisimap`, `mac.wifisimfw`.
- **Chosen by the kernel:** `mac.bridge`, how the Pi reaches the Mac. On a real board it is always `gpio`.
- **Developers' leftovers, not described upstream:** `mac.classic.limit`, `mac.filestrace`, `mac.framecheck`,
  `mac.frametest`, `mac.jitwatch`, `mac.scclog`, `mac.sndgap`, `mac.vblktrace`.
- **Not in this fork's kernel:** everything that begins with `pc` or `a2` (a PC card and an Apple II card). They need a
  kernel built with extra parts, and are ignored here.

---

## 16. What this fork adds

| Setting | Difference from upstream 0.23.1 |
|---|---|
| `mac.board=512ke-scsi` | New. 0.23.1 takes it for a plain `512ke`, with no SCSI |
| `mac.sescsi`, `mac.sescsiwait` | Also work with `512ke-scsi` |
| `mac.adb` on `solo` | USB and Bluetooth keyboards and mice work from the start, before the System loads |
| `mac.pram8a` on `solo` | The Mac's own choice of addressing is kept; `once` is new |
| `mac.cpldclk` | New |

**What has been tried.** `512ke-scsi` has been tested in a simulator only: no disk was read and no board has been built yet.
The changes to the `solo` board were confirmed on a real Pi Zero 2 W for the mouse and for 24-bit mode; the keyboard is still
to be confirmed there.
