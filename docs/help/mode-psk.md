# PSK

PSK is the everyday keyboard mode: you type, the other station reads, and
you take turns. **BPSK31** is by far the most used. It is narrow, simple to
tune, and works at low power, so there is nearly always someone to talk
to.

The PSK family is large, more than fifty modes, but they are all the same
idea at different speeds, with or without error correction.

## Which one

| Mode | Speed | Width | Use it for |
|---|---|---|---|
| **BPSK31** | About 50 words a minute | 31 Hz | Keyboard chat. Start here. |
| **BPSK63** | About 100 | 62 Hz | Chat with fast typists, contests, and paths with flutter (polar paths, aurora), where it often prints better than BPSK31 |
| **BPSK125** | About 200 | 125 Hz | Sending prepared text or a file on a good path |
| **BPSK250** to **BPSK1000** | Faster still | 250 to 1000 Hz | Strong signals only; mostly VHF |
| **BPSK63F** | About 55 | 62 Hz | Chat with error correction: slower than BPSK63, cleaner on a poor path |
| **PSK125R**, **PSK250R**, **PSK500R**, **PSK1000R** | About 110, 220, 440, 880 | 125 to 1000 Hz | Messages and files, with error correction and protection against fading. Much used with [NBEMS](nbems.md). |
| **QPSK31** to **QPSK500** | As BPSK | As BPSK | Error correction at the same speed and width as BPSK. Little used: see below. |
| **8PSK125** to **8PSK1200F** | Very fast | 125 to 1230 Hz | Fast file transfer on a strong, clean path |
| Names with **C** and a number, such as **PSK250RC6** | The single mode's speed, times the number | 320 to 2750 Hz | Several signals side by side. Fast file transfer where the width is allowed. |

Speeds are for plain lower-case text. The width is also shown by the two
yellow lines on the waterfall when you choose the mode.

> A faster mode needs a stronger signal. Each doubling of the speed needs
> about twice the power to print as well. If BPSK63 prints badly, drop to
> BPSK31 before you turn the power up.

## What the letters mean

| Letters | Meaning | On the air |
|---|---|---|
| **B** (BPSK) | The plain signal, no error correction | An error in the signal is an error on your screen: a burst of noise prints a few wrong letters |
| **Q** (QPSK) | Error correction added, same speed | Fewer errors on a noisy path. Tuning must be within a few hertz, and both stations must use the same sideband: if a QPSK signal is well tuned and prints rubbish, press **REV**. |
| **8** (8PSK) | Three times the information on the same width | Fast, but needs a strong, steady signal and a clean transmitter |
| **F** | Error correction | Slower than the same mode without it, cleaner text |
| **FL** | Error correction with long protection against fading | For paths with slow, deep fades. Text appears a few seconds late. |
| **R** (robust) | Error correction and protection against fading, at half the speed | Clean text through noise bursts and short fades |
| **C** and a number | That many signals side by side | Speed and width both multiplied |

Both stations must be in exactly the same mode. BPSK31 does not read
QPSK31, and PSK125R does not read BPSK125.

## Tuning

- **Click the signal.** In PSK the decoder moves onto the nearest signal by
  itself. **Shift**+click tunes exactly where you clicked.
- **◀** and **▶** jump to the next PSK signal below or above.
- The **Signal browser**, at the right, reads every signal of the chosen
  PSK mode on the waterfall at once. A new station's line starts with its
  first words. Click a line to tune to it. See
  [Signals heard](signals-heard.md).
- Leave **AFC** on. It holds the decoder on a station that drifts.
- **Watch the scope**, at the right of the waterfall: "Locked on" when the
  decoder holds the signal. See
  [The tuning scope](tuning.md#the-tuning-scope).

A PSK31 signal looks like a pair of fine lines close together while the
station is idle, and fills in as it types. See
[Reading the waterfall](waterfall-basics.md).

## Sending a clean signal

PSK punishes an overdriven transmitter more than any other mode: the
signal spreads into fainter copies on both sides and covers the stations
next to you, and it gets no easier to read.

1. Set the transmit level so the radio's **ALC does not move**. See
   [Setting receive and transmit levels](levels.md).
2. Use less than full power: a third to a half of the radio's rating is
   usual. Twenty or thirty watts of clean BPSK31 goes round the world.
3. Ask for an **IMD** report, or read the other station's (next section).

## The reports: S/N and IMD

While a PSK station is idle (transmitting, but not typing), SimpleDigi
measures its signal and shows two numbers in the middle of the main
window:

| Report | What it is | What is normal |
|---|---|---|
| **S/N** | How far the signal is above the noise, in dB | 10 dB or more prints almost perfectly; below about 5 dB errors appear |
| **IMD** | How clean the transmitter is, in dB. More negative is cleaner. | **-24 dB or better** (such as -28) is clean. **-20 dB or worse** (such as -15) means the station is overdriving. |

IMD is measured only in **BPSK31**, on a steady, idle signal well above the
noise. In the other PSK modes the second reading is **Phase**: how cleanly
the signal arrives, in per cent. Higher is better. A weak signal gives a poor IMD reading whatever the
transmitter is doing, so do not report a bad IMD to a station you can
hardly read.

When someone tells you your IMD is poor, turn the transmit level down,
not the power control up.

## Typing

- **Lower case is quicker.** PSK gives the common lower-case letters the
  shortest codes. `cq cq de` goes out noticeably faster than `CQ CQ DE`.
- When you stop typing, the transmitter stays on and sends an idle signal.
  The other station sees no text and its decoder stays locked. Press
  **RX** when you have finished, or end a macro with `<RX>`.
- Any character on the keyboard can be sent.

## Settings

On the **PSK** page of [Settings](settings.md). Most stations never change
them.

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Snap-to-signal search width** | 50 Hz | How far either side of your click the decoder looks for a signal. Narrow it to 25 Hz on a crowded band, when clicks keep landing on the wrong neighbour. |
| **Snap-to-signal threshold** | 9 dB | How strong a signal must be before the decoder snaps to it. Lower it to 6 dB to catch weak signals with a click; raise it if clicks snap onto noise. |
| **Lock onto the station's carrier (BPSK)** | On | Reads each symbol against the station's steady carrier rather than against the symbol before it. Weak BPSK signals print up to about 1 dB better, and the PSK-R modes a little better. QPSK and 8PSK do not use it. The signal browser reads its lines the same way. Turn off only to compare with the older receiver. |
| **Fade in the start of a PSK transmission** | Off | Raises your signal smoothly when a transmission starts. Turn on if your amplifier or the radio's ALC kicks at the start. |
| **Pilot tone in 8PSK and OFDM modes** | Off | Sends a faint steady tone beside an 8PSK signal that the other receiver uses to follow drift. Turn on for 8PSK contacts with drifting radios; both stations benefit. |
| **Pilot tone level** | -30 dB | How strong the pilot is. Raise it only if the other station cannot lock on. |

The signal browser's settings (**Scanner channels**, **Clear scanner text
after**) are on the **All modes** page.

## A BPSK31 contact

A full walk-through is in [Your first contact](first-contact.md). In
short:

1. Choose **BPSK31**. Look at 14.070 MHz by day, or 7.070 MHz (7.040 in
   Europe) in the evening, with the radio on USB.
2. Click a station calling CQ, wait for it to finish, and answer with its
   call, then yours.
3. Exchange names, locations and signal reports. Macros do most of the
   typing: see [Macros](macros.md).

## When it does not work

| What happens | Try this |
|---|---|
| Rubbish prints from a signal that looks right | Wrong speed: try **BPSK63** if the signal is twice as wide as the yellow lines. In QPSK, try **REV**. |
| Text prints, with wrong letters now and then | Normal for BPSK on a noisy band. Turn **SQL** on to hide noise between overs. |
| The decoder jumps to a stronger neighbour | Turn **AFC** off, **Shift**+click the station you want, and narrow the radio's filter if it has one |
| Clicking never lands on the signal | Use **Zoom**, or lower **Snap-to-signal threshold** |
| You are told your signal is wide, or your IMD is poor | Turn the transmit level down until ALC shows nothing. See [levels](levels.md). |
| The report reads "IMD ---", or none is shown | The station is typing, too weak, or not in BPSK31, the only mode that measures it. Wait for it to idle. |

More help: [Troubleshooting](troubleshooting.md).
