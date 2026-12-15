# Reading the waterfall

The waterfall is the coloured picture across the top of the main window. It
is how you find stations. A few minutes of learning to read it saves hours
of guessing.

## What it shows

- **Left to right is frequency.** The scale along the top is in Hz of audio:
  a signal at 1500 is a 1500 Hz tone in the radio's audio. When SimpleDigi
  knows the radio's frequency, the scale along the bottom gives the real
  frequency on the air. With [wideband IQ](iq-input.md) the scale is in MHz
  throughout.
- **Top to bottom is time.** The newest line is at the top and it scrolls
  down. At its usual height the picture shows about the last ten seconds.
  Drag the line under the waterfall down for a taller picture that shows
  more, up to a little over half a minute.
- **Colour is strength.** Black and dark blue are the noise of the band.
  Stronger signals go through light blue and yellow to red, and the very
  strongest are white.
- **The line graph above it** shows the same thing at this instant: peaks
  are signals.

So a station sending on one frequency draws a **vertical stripe** that runs
down the picture for as long as it transmits. When it stops, the stripe
ends, and the gap scrolls down after it.

## Your own marks

| Mark | What it is |
|---|---|
| Yellow triangle on the scale | Where the decoder is tuned. |
| Yellow lines with a tint between them | The width of the mode you have chosen. A signal you want to read should fit between them. |
| Green dashed line | Where the decoder has followed a drifting signal to (with **AFC** on). |
| Red line marked TX | Where you will transmit, while [HOLD TX](tuning.md#hold-tx-stay-on-your-own-frequency) is on. |
| Small labels | Signals SimpleDigi has named for you. Click one to switch to that mode and tune there. See [Signals heard](signals-heard.md). |

Move the pointer over the waterfall and it shows the frequency under it.

## Tuning with it

- **Click** a signal to tune the decoder to it. In PSK the decoder moves
  onto the nearest signal by itself; hold **Shift** as you click to tune
  exactly where you clicked.
- **The mouse wheel** moves the tuning 10 Hz at a time, or 1 Hz with Shift.
- **◀ ▶** under the waterfall jump to the next signal below or above (PSK,
  RTTY and SCAMP).

Put the signal between the two yellow lines. Text appears in the
**Receive** pane a moment later, if the mode is right. More in
[Tuning in a signal](tuning.md).

## Changing the view

Under the waterfall, at the right:

- **View**: how much of the audio to show. **300–2700** is what a normal
  radio filter passes and suits most operating. **0–3000** and **0–4000**
  show more when your radio's filter is wide.
- **Zoom**: 2 kHz around where you are tuned. Press it again for 1 kHz, and
  again for 500 Hz, to line up on a narrow signal.
- **Contrast**: how strong a signal must be to stand out. It changes only
  the picture, not what is decoded. If everything is dark, move it until
  the noise is dark blue and signals stand out clearly. If the whole
  picture is bright, move it the other way.

> A waterfall that stays bright from edge to edge whatever the contrast
> usually means the audio is too loud. See
> [Setting receive and transmit levels](levels.md).

## What the common modes look like

Width is the first clue, and how the signal sounds is the second. You can
listen as you watch: turn on **Listen to the received audio** in the audio
button's panel.

| Mode | How wide | What you see | What you hear |
|---|---|---|---|
| [PSK31](mode-psk.md) | About 60 Hz | A narrow stripe that looks like two fine lines close together while the station idles, and fills in as it types | A steady warble |
| [RTTY](mode-rtty.md) | About 250 Hz | Two separate lines 170 Hz apart, flickering between them | A fast two-tone rattle |
| [CW](mode-cw.md) | Very narrow | One thin line broken into dots and dashes | Morse |
| [JTTY](mode-jtty.md) | About 125 Hz | A narrow band of four tones close together, stepping slowly from one to another | A slow, soft warble |
| [MFSK16](mode-mfsk.md) | About 300 Hz | A band of short dashes that hop about, like scattered notes on sheet music | A fluttering tune |
| [Olivia](mode-olivia.md) | 250 to 2000 Hz; 500 is common | Like MFSK but slower and wider, with clear separate tones | A slow, musical warble |
| [Hellschreiber](mode-hell.md) | About 350 Hz | A speckled, grainy stripe | A scratchy buzz |
| [MT63](mode-mt63.md) | 500 to 2000 Hz | A solid, even block with sharp edges | A roar, like rushing noise |

Signals that start and stop exactly on a 15 second rhythm, many side by
side in the same 3 kHz, are FT8. SimpleDigi does not decode FT8.

## Let SimpleDigi tell you

You do not have to recognise modes by eye.

- **SigID**, a button at the top of the window, at the right, looks at the signals and labels them with its best guess of the mode.
- Many stations send a short burst called **RSID** before they start, which
  names their mode exactly. When one is heard, SimpleDigi offers to switch
  and tune for you. Turn on **Listen for RSID** in **Settings**.
- In PSK, RTTY and CW the **Signal browser** at the right decodes every signal
  on the waterfall at once. Read down the list and click the one you want.

See [Signals heard: RSID, SigID and the signal browser](signals-heard.md).

## Signs of trouble

| What you see | What it usually is |
|---|---|
| A signal with fainter copies of itself on both sides | That station is overdriving its transmitter. If it is you, see [levels](levels.md). |
| Thin lines at even spacing that never stop | Interference from a power supply or a computer, not a station. |
| A stripe that slowly slants | That station's radio is drifting. Leave **AFC** on and the decoder follows it. |
| Nothing but black | No audio is arriving. Check the audio button reads **running** and the level meter shows a bar. |
| Signals only in part of the width, sharp edges either side | The radio's filter is narrower than the view. Widen the filter on the radio. |

Next: [Your first contact](first-contact.md).
