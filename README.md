# SPECS

A ZX Spectrum 48K and 128K for the Atari ST. It compiles Z80 code to 68000 code as it runs, and shows it in a GEM window or
full screen in ST low resolution (320 x 200, with the border).

(C) 2026 Francis C Bullen. Free software: GNU GPL, version 2 or later, see [LICENSE](LICENSE).

### SpriNT

Under SpriNT, full screen gets a workspace of its own (`sprint/fullscr/fullscr.txt` describes the call), so other programs go on running
and Control-Alternate-1 to 9 change to another workspace and back. SPECS stands still while its full screen is not shown.
A window in a workspace that is not shown counts as one in the background: it is not drawn, and it pauses if that option is on. It is off until it is chosen.
A joystick in port 1 also works in a window there, while the window is in front.
On other systems, and if SpriNT says no, full screen takes the whole machine as before.

## Starting it

Put the Spectrum's ROM beside `SPECS.PRG`, or in a folder `ROMS` there:

| | |
|---|---|
| `48.ROM` (or `SPECTRUM.ROM`) | 16384 bytes, for the 48K |
| `128.ROM` (or `128-0.ROM` and `128-1.ROM`) | 32768 bytes, for the 128K |

If there is none, SPECS asks for the file and remembers it in `SPECS.INF`. The ROMs are Amstrad's copyright: they are not part of
SPECS, and `.gitignore` keeps them, and games, out of the repository.

It needs 1 MB for a 48K Spectrum and 2 MB for a 128K. To open games with a double click, install SPECS as the application
for `.Z80`, `.SNA`, `.TAP` and `.TZX`.

## Files

| | |
|---|---|
| `.SNA`, `.Z80` | snapshots, 48K and 128K; also saved. All three versions of `.Z80` are read |
| `.TAP`, `.TZX` | tapes. Ordinary blocks load at once; protected and fast loaders are played as sound, which starts by itself |
| `.SCR` | screens; also saved |

A tape with a loader of its own takes as long as on a Spectrum, or longer on a slow machine. For games in several parts there are
*Rewind*, *Start* and *Eject* in the Machine menu. Not supported: `.SZX`, disk images, TZX blocks 15, 18 and 19.

## Keys

| | |
|---|---|
| left Shift | Caps Shift |
| right Shift, Alternate, Control | Symbol Shift (Control has the menu's shortcuts in the window) |
| arrows, Backspace, Esc | with Caps Shift: 5 6 7 8, 0, 1 |
| **F10** | full screen. In full screen: back to the window, and it runs on, even while another window is in front |
| **F9** | sleep: back to the window, and everything stands still. F9 or full screen wakes it |
| Undo | back to the window as it was: *Pause in background* decides |
| Control-Alternate-Esc | in full screen: ends SPECS |
| **F8** | in full screen: reset, and load the tape again |

In full screen a joystick in port 1 is a Kempston, Sinclair or cursor joystick.

## In a window

SPECS takes turns with other programs, draws through the VDI, only where its window can be seen, and by default stops completely
while another window is in front. It uses the nearest of the system's colours; *Spectrum's colours* sets the palette while its
window is in front (16 colours only). The title shows the speed. The file selector and messages are the system's own, which stop
other programs under plain MultiTOS while they are open.

## Speed

Below 100% everything runs in slow motion; nothing is left out except pictures. Measured by counting 68000 cycles in the test program, not on
an Atari: of 272 snapshots about a third ran below 40% on an 8 MHz ST, about a third at 40-60%, and a quarter at 80% or more.

*Steady 50 Hz* (Options) keeps the Spectrum's clock right on a slow machine: a frame always takes a 50th of a second, and the Z80 gets as much of
its own time in it as there is, at least a quarter. Music and whatever is timed by the interrupt then have their real speed. Games that wait for the interrupt
with time to spare run at full speed; those that use the whole frame become jerky or slower, and a few may not like it. The title
shows how much of its time the Z80 gets. While a tape loads it is off.

*Exact flags* is for programs that go wrong: every flag and the R register are then kept exactly. It is slower, and is used by itself
while a protected tape loads.

## What is not exact

- Contended memory and the floating bus are not there, so border stripes and multicolour effects can be off.
- Without *Exact flags*, H, N and parity are kept only where the code can be seen to use them, and R is worked out from the time.
- Bits 3 and 5 of F are kept only between POP AF and PUSH AF.
- The beeper: samples on machines with DMA sound while the speed is 97% or more, else a tone of about the same pitch.

## Building

    make                    SPASM=folder if spasm is not in ../spasm
    make test               needs python3, a C compiler and 48.ROM
    make check          SPECTEST.TOS: the same without a second machine, for emulators; see tests/check.c
    sh tests/run.sh FOLDER  compares all snapshots in a folder

It is built with [spasm and spcc](https://github.com/FrankBRetro/spasm), whose library (MIT licence) is linked in.

| | |
|---|---|
| `src/jit.c` | the compiler: start with the comment at the top |
| `src/z80rt.s` | what compiled code calls |
| `src/machine.c` | memory, frames, interrupts, ports |
| `src/tape.c`, `files.c` | formats |
| `src/video.*`, `sound.c`, `hw.s` | the picture, the sound chip and DMA, the keyboard |
| `src/main.c`, `full.c` | GEM, and full screen |
| `tests/emu` | a 68000 with cycle counts and a simulated GEM (from spasm's tests, MIT licence), and a plain Z80 to compare with |

## Tested

In simulators, and under SpriNT in SpriNTtoMac (headless, 32 bits): window, full screen and `SPECTEST`. **Not yet tried:** Hatari, a real ST, STE, TT or Falcon, MultiTOS and MagiC, the sound, the joystick, DMA sound,
screens with 2 and 8 planes, and the Falcon's and TT's full screen.
