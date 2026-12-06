# Setting receive and transmit levels

Two levels matter. The receive level decides how well you decode. The
transmit level decides whether your signal is clean or splatters over the
stations beside you. Set both once; they are remembered.

SimpleDigi keeps one pair of levels for a TCI radio and another for a sound
card, so changing between the two does not upset either.

## Receive level

Look at the meter beside **Gain**, at the top of the main window. It shows
how loud the audio reaching the decoder is, and the number beside it is the
loudest peak in dBFS (0 is the most a computer can represent).

| The meter | What it means |
|---|---|
| Green, around the middle, on band noise | Good. Leave it alone. |
| Green but only a sliver at the left | Too quiet. Raise **Gain**, or the radio's audio output. |
| Near the right end on strong signals | Too loud. Lower **Gain**. |
| **Red** | Clipping: the audio is too loud to be represented and is being flattened. Decoding suffers. Lower it now. |

The exact number matters little. Anywhere from about -40 to -10 dBFS on
band noise is fine, as long as the strongest signals never turn the meter
red.

When the audio clips, a yellow line under the top bar tells you where to
fix it:

- **"lower the gain here"**: the **Gain** slider will cure it.
- **"lower the level at the radio"**: the audio was already flattened before
  it reached SimpleDigi, and **Gain** cannot repair that. Lower the radio's
  audio output, or with a sound card the input level in your computer's
  sound settings.

> A faint waterfall is not a reason to raise the gain. Use the **Contrast**
> slider under the waterfall for that. It changes only the picture.

## Transmit level

The aim: full power with **no ALC action**. ALC is the radio's own
protection against too much audio. When its meter moves, the radio is
squashing your signal, and a squashed digital signal becomes wide and
distorted. Other stations see it as bars on both sides of your signal, and
it decodes worse, not better.

More audio does not mean a better signal. Past the right point it only
means a dirtier one.

### How to set it

Do this into a dummy load if you have one, or on a clear frequency.

1. Set the radio's power control to the power you want.
2. Press **Unlock TX**, then **Tune**. SimpleDigi sends a steady tone.
3. Watch the radio's ALC meter and its power meter.
4. Move the **Level** slider, at the bottom right of the main window. If
   the ALC meter moves, lower **Level** until it just stops. If the ALC is
   still and the power is low, raise **Level** until the power stops rising
   or the ALC just starts to move, then back off a little.
5. Press **Tune** again to stop. It also stops by itself after 30 seconds,
   to protect the radio.

> **Tune** sends a full, steady carrier. Do not hold it longer than your
> radio and amplifier are happy with, and never without an antenna or a
> dummy load connected.

### Where to begin

| Connection | Level to begin with | Notes |
|---|---|---|
| TCI | -6 dB | Most radio programs take this without trouble. Set the power with the radio's drive control. |
| Sound card | -30 dB | A radio's USB input is very sensitive. The slider stops at -30; **Sound card transmit level** in **Settings** goes lower. You can also lower the output level in your computer's sound settings, or the radio's USB input level in its menu. |

### Modes that need extra care

Some modes send a tone that is always at full strength: RTTY, MFSK, Olivia.
They are forgiving. Others change in strength as they send: PSK31 and the
other PSK modes, and MT63. These are the ones that go wide when overdriven,
and their power meter reads lower than on **Tune** even when all is well.
In PSK31, about half the tune power on the meter while idling is normal. Do
not turn the level up to "fix" it.

## How you know it is right

- The ALC meter does not move, or barely, while you transmit.
- Stations give you good reports. In PSK, an IMD report of -24 dB or better
  (a larger number after the minus) means a clean signal.
- Nobody tells you that you are wide.

## Long transmissions

Digital modes transmit continuously, which is harder on a radio than
speech. If your radio is not rated for full power all the time, run it at
half its rated power or less. A clean 25 watts is plenty for most digital
contacts.

Next: [Reading the waterfall](waterfall-basics.md).
