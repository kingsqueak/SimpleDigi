# MFSK

MFSK sends one tone at a time out of a set of 8, 16 or 32, hopping from
one to the next. Every mode in the family corrects errors, so the text
stays clean on a signal that fades or is deep in the noise. **MFSK16** is
the classic: a good choice for a long-distance keyboard contact when
BPSK31 prints rubbish.

Four of the modes can also carry pictures.

## Which one

| Mode | Speed | Width | Use it for |
|---|---|---|---|
| **MFSK16** | About 58 words a minute | 235 Hz | Keyboard contacts on weak or fading paths. Start here. |
| **MFSK8** | About 36 | 240 Hz | Weaker signals still. Needs steadier radios: the tones are only 8 Hz apart. |
| **MFSK4** | About 18 | 120 Hz | The weakest signals, with very stable radios at both ends |
| **MFSK11**, **MFSK22** | About 40 and 80 | 160 and 325 Hz | In-between speeds, little used |
| **MFSK31** | About 55 | 220 Hz | MFSK16's speed with tones twice as far apart: easier to tune, kinder to a drifting radio |
| **MFSK32** | About 120 | 470 Hz | Fast chat, bulletins, and pictures. Much used for broadcasts of text and pictures on shortwave. |
| **MFSK64**, **MFSK128** | About 240 and 480 | 940 and 1875 Hz | Files and messages on a good path, VHF and FM |
| **MFSK64L**, **MFSK128L** | As above | As above | The same with very long protection against fading. Text arrives many seconds late, most of it after the station has stopped: for files, not for chat. |

Speeds are for plain lower-case text. Any character on the keyboard can be
sent, accented letters too; lower case goes fastest.

> The lower the number, the weaker the signal it reads, and the steadier
> both radios must be.

## Tuning

MFSK is the family that asks most of your tuning: to read a station the
decoder must sit within a quarter of the gap between two tones, about
**4 Hz** for MFSK16, **1 Hz** for MFSK4, 8 Hz for MFSK32. With **AFC** on
it gets there by itself.

- **Click the middle of the signal.** With AFC on the decoder looks for
  the station's tones within a quarter of the mode's width either side
  of where you clicked: **60 Hz** for MFSK16 and MFSK8, **30 Hz** for
  MFSK4, up to **100 Hz** for the wide modes. Once it has heard every one
  of the station's tones, the lowest and highest too, it moves onto them,
  and AFC then follows any drift.
- That takes a few seconds on a clear signal: the first words print as
  rubbish or not at all. On a weak one it takes longer, and a signal you
  can barely see may not be found at all: then tune by hand as below.
- An **idle** station sends only its lowest tone, which shows as a steady
  line at the left edge of the signal. That is not enough to find: the
  decoder waits until the station sends text.
- **By hand:** the two yellow lines show the width. Put them exactly over
  the edges of the signal: the lowest tone on the left line, the highest
  on the right, or the left line on an idle station's steady tone. Use
  **Zoom** to see what you are doing.
- Easiest of all: when the station sends an **RSID**, press **Switch and
  tune** and you are tuned exactly. See
  [Signals heard](signals-heard.md). Send one yourself so others can do
  the same.

If a well-tuned signal prints nothing at all, press **REV**: the station
may be on the other sideband. Use USB, like everyone else.

## Receiving

Text does not appear at once. The error correction works over a second or
two of signal (much longer in the L modes), so the first letters come a
moment after the station starts, and the last ones a moment after the
waterfall goes quiet.

When a signal is being read, its strength shows beside the AFC and SQL
switches, as `s/n` in dB.

**SQL** hides the noise letters between transmissions. MFSK reads signals
too weak to see, so set the slider low, or turn SQL off for the weakest
ones.

## Pictures

MFSK16, MFSK32, MFSK64 and MFSK128 can carry a picture in the middle of
the text. The station sends a line like `Pic:320x240C;` (which prints in
the Receive tab) and the picture follows, drawn line by line in the
**Picture** tab. `C` means colour. Press **Save as PNG…** to keep it.

The picture is sent as plain sound: it is not error corrected like the
text, so noise shows as speckles and fading as light and dark bands.

- Be tuned in **before** the picture starts. A picture joined part-way is
  lost.
- A mistuned picture comes out too light or too dark overall; with the
  sidebands crossed it comes out as a negative.
- A slanted picture means the two sound cards' clocks differ. See
  [Messages and pictures](messages-pictures.md).

To send one, see [Sending a picture](messages-pictures.md#sending-a-picture).

## Sending

MFSK sends one tone at full strength all the time. It does not spread
when overdriven the way PSK does, but it is **continuous full power**: run
the radio at half its rating or less unless it is made for it. See
[Setting receive and transmit levels](levels.md).

When you stop typing the transmitter stays on, idling. Press **RX**, or
end a macro with `<RX>`. The last of your text goes out a second or two
after you press it; SimpleDigi waits for that before it stops.

## Settings

On the **MFSK** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Drift following speed (symbols)** | 32 | How quickly AFC follows a drifting station. Lower it (16) for a station that drifts fast; raise it (64) if the tuning wanders on a weak, noisy signal. |
| **Fade in and out at start and end** | On | Leave on: it keeps clicks off the start and end of your transmission |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints from a clear signal | Check **AFC** is on, click the middle of the signal and give it a few seconds of text. Or tune by hand, with **Zoom**. Then try **REV**. Then check the mode: MFSK16 and MFSK8 are nearly the same width but do not read each other. |
| The decoder jumps onto another signal nearby | Another MFSK station within reach is being found. Tune on the one you want; if it keeps happening, turn **AFC** off once you are tuned. |
| Text comes in bursts with gaps | The signal is fading below what this mode reads: ask for a slower mode, or try [Olivia](mode-olivia.md) |
| Good text turns to nothing after a while | A radio has drifted. Retune; lower **Drift following speed** if it keeps happening. |
| The tuning wanders off during pauses | Noise is pulling the AFC: turn **AFC** off once you are tuned |
| The first words of each transmission are missing | Normal if you tuned in after the start. Otherwise turn **SQL** off. |
| A picture is shifted sideways | Usual outside MFSK16, 32, 64 and 128, and when you tuned in late |

More help: [Troubleshooting](troubleshooting.md).
