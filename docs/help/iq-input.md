# Wideband IQ input

With a radio connected over TCI, SimpleDigi can take the radio's **IQ
stream** in place of its audio. Think of it as a slice of the band itself,
taken before the radio's filters, where audio is what is left after them.

## What it gives you

- **A 9 kHz waterfall**, three times what an audio connection shows, with
  the real frequencies along its scale.
- **Tuning without touching the radio.** You click a signal and the decoder
  goes there; the radio's dial stays where it is.
- **Replies on the right frequency.** When you transmit, your signal goes
  out exactly where you were receiving.

Start with the ordinary audio connection. Come back here once you are at
home with it.

## Turning it on

1. Click the audio button at the top of the main window.
2. Under **TCI server (the radio)**, tick **Wideband IQ**.
3. Click **Connect**. If the radio program is connected already, ticking the
   box is enough: SimpleDigi reconnects for IQ at once.

The button now reads **TCI IQ**. If the waterfall stays black, look in your
radio program for a setting that turns on its IQ output over TCI.

### The level reads very low: that is normal

IQ is the receiver's samples as they are, before the radio program's AGC and
gain, so those two no longer matter. The level meter reads far lower than with
audio: around -100 dBFS on a quiet band is usual. Nothing needs turning up:
SimpleDigi raises the quiet IQ channel to the level the decoders need
before they hear it, so the receive gain can stay at 0. The meter and the waterfall still
show the level as it comes from the radio, so the bar beside **Gain** can
be empty while all is well: go by the number beside it and the waterfall.

## What changes in the window

| Where | With audio | With IQ |
|---|---|---|
| The waterfall's scale | Audio, in Hz | Frequencies on the air, in MHz |
| The box below the waterfall | **Carrier**, in Hz | **Frequency**, in MHz: where the decoder listens and where you transmit |
| The frequency at the top | One box, the radio's dial | Two: **Dial** and **Centre** |
| The **View** buttons | 0–4000, 0–3000, 300–2700 | **9 kHz** (the whole window) and **4 kHz** (around the decoder) |

**Zoom** shows 2 kHz around the decoder either way; press it again for
1 kHz, and again for 500 Hz.

## Dial and Centre

These are two different things, and it helps to keep them apart.

- **Centre** is the middle of the 9 kHz window you are looking at. Moving it
  only changes what SimpleDigi looks at. The radio is not retuned, so other
  programs using the same radio are not disturbed.
- **Dial** is the radio's own frequency (its VFO). On the waterfall it is a
  dashed line.

Each time SimpleDigi starts with IQ, it puts the window and the decoder on
the radio's dial and shows the whole 9 kHz. A small purple notch on the
scale marks the centre.

To move the window: drag the waterfall's scale left or right, or type a
frequency in **Centre** and press Enter.

The window can go only as far as the radio's IQ stream reaches. At the
lowest stream rate (48 kHz) that is about 17 kHz either side of where the
radio is tuned; a higher rate set in the radio program reaches further. To
go beyond that, or to another band, tune the radio: type in **Dial**, or use
the radio program.

## Transmitting

A radio sends at its dial frequency plus the audio tone it is given. So when
you transmit, SimpleDigi **moves the radio's dial** to put your signal
exactly on the decoder's frequency. It keys only after the radio has
confirmed the new dial. You will see the dashed dial line jump when you
first transmit on a new frequency. This is as it should be.

After the transmission the dial stays where it was put. The window and the
decoder do not move.

> If the radio's tuning is locked, it cannot follow, and the transmission is
> not started. The line under the text box then reads "the radio did not
> take the dial it needed". Unlock the radio's tuning.

The audio tone used is 1500 Hz (**Transmit tone with I/Q source** in
**Settings**), the middle of most transmit filters. There is seldom a
reason to change it.

## I/Q swap

A few radios send their IQ stream mirrored. Then every station shows on the
wrong side of the centre and nothing decodes.

To check: tune the radio's dial a little below a station whose frequency
you know. The station must show **above** the dial line, at its own
frequency. If it shows below, turn **I/Q swap** on (it is beside the level
meter while IQ is in use). SimpleDigi remembers it for that radio.

## Noise blanker

Clicks and crackle, from a car's ignition, an electric fence, a switching
power supply or a light dimmer, can wipe out a weak signal completely: each
click is far stronger than the station, and the decoder's narrow filters
spread it out over tens of milliseconds. **NB**, beside **I/Q swap**, cuts
each click out of the radio's IQ stream before SimpleDigi filters it.

- Turn it on when you hear or see clicks: short bright speckles or vertical
  lines across the whole waterfall.
- Leave it off on a quiet band. Each click is cut out of everything in the
  stream for a fraction of a millisecond, strong stations included, so with
  no clicks it can only take something away.
- It does nothing for steady noise, hiss or a buzz that never stops.
- **Noise blanker threshold** in **Settings** sets how much a click must
  stand above the band to be cut out: 15 dB suits most bands. Lower it to
  catch weaker clicks; raise it if strong stations start to sound choppy.

## When to stay with audio

- Your radio program does not offer IQ over TCI.
- You want the radio's own filters and noise reduction to work on what the
  decoder hears. IQ is taken before them (apart from SimpleDigi's own
  [noise blanker](#noise-blanker)).
- You use a sound card. IQ needs TCI.

See also [Tuning in a signal](tuning.md).
