# Recording and playing audio

SimpleDigi can record what the radio hears, play a recording back through
the decoder as if it came from the radio, let you listen to the band on a
speaker or headphones, and turn the text box into a sound file instead of
transmitting it. All but the last are under the audio source button at the
top of the main window.

What they are good for:

- **A record of a signal**: a net, a rare mode, a station you could not
  read. Play it back later and try other modes and settings on it.
- **Reporting a problem**: a recording of the signal that would not decode
  is the most useful thing you can send.
- **Practice**: decode recordings without a radio.
- **Testing**: make a sound file of your own transmission and decode it.

## Recording the received audio

1. Click the audio source button, then **Record the received audio…**
2. Choose where to save it. SimpleDigi suggests a name with the date and
   time, such as `simpledigi-rx-20261204-143207Z.wav`.
3. **● REC** appears in the top bar with the time recorded so far.
4. To stop, click **● REC**, or **Stop recording** under the audio source
   button.

The status line then names the file and how long it is. The file is a
plain WAV of what the decoder hears, after the **Gain**: about 1 MB a
minute. The time you spend transmitting is left out, since nothing is
received then. A recording stops by itself after 24 hours, or if the disk
fills.

With [wideband IQ](iq-input.md) the recording is of the decoder's audio,
not the whole IQ window.

## Playing a recording

1. Click the audio source button, then **Open a recording…** under **A
   recording (WAV)**.
2. Choose a WAV file.

The recording takes the radio's place: the waterfall shows it, the decoder
reads it, and everything you can do with a live signal you can do with it,
apart from transmitting. Two choices above the button:

| Choice | What it does |
|---|---|
| **As fast as possible** | Plays the file faster than real time, to decode a long recording quickly. The waterfall moves too fast to watch. |
| **Loop** | Starts again at the end, so you can try one setting after another on the same signal |

Without **Loop**, the file plays once and stops. To go back to the radio,
connect it again under the audio source button, or **Close the audio
source**.

## Listening to the band

**Listen to the received audio**, under **Record and listen**, plays what
the decoder hears on a speaker or headphones, so you can hear the band
while you watch the waterfall.

| Control | What it does |
|---|---|
| **On** | Where to play it. Choose headphones or a second output, not the output that goes to the radio. |
| **Volume** | -40 to 0 dB. About -12 suits most speakers. |

It goes silent while you transmit. If the output cannot be opened, a red
line under the choices says why.

> With a sound card, do not choose the radio's own output here: what you
> hear would be sent to the radio.

## Sending the text box to a WAV file

**Macros ▾**, then **Send the text box to a WAV file…**, makes the sound of
the text box, in the mode and at the carrier in use, into a WAV file.
Nothing is transmitted and transmit need not be unlocked.

1. Choose the mode and the carrier.
2. Type the text in the text box.
3. **Macros ▾**, **Send the text box to a WAV file…**, and choose where.

The status line says how long the file is. Uses: a sample of a mode to
share, a test signal for another program's decoder, or a check of your own
setup: open the file with **Open a recording…** and see that it decodes.

## When it does not work

| What happens | Try this |
|---|---|
| **Record the received audio…** cannot be pressed | This window is monitor-only, or not connected to the engine |
| "Recording saved … (stopped: the file could not be written)" | The disk is full or the folder cannot be written to; choose another place |
| A recording plays but nothing decodes | Choose its mode, and tune to the signal on the waterfall as usual |
| Listening is silent | Check **On**, the **Volume**, and the computer's own volume for that output. It is silent while you transmit. |
| "Type the text to put in the file in the transmit box first" | The text box is empty |

More help: [Troubleshooting](troubleshooting.md).
