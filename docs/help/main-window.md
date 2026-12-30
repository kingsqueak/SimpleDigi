# A tour of the main window

The main window is where you operate. From top to bottom it has eight
bands. This topic names each part and what it is for; the topics linked
from here describe them control by control.

| From the top | What it is for |
|---|---|
| The top bar | The engine, the audio source, the radio's frequency, the mode, and the **ON AIR** lamp |
| Yellow lines | Warnings and offers, shown only when there is something to say |
| The waterfall | The signals the radio hears; click one to tune to it |
| The receive controls | Where the decoder is tuned, AFC, REV, squelch, and how the waterfall is shown |
| The contact | The station you are working: call, name, reports, and the log buttons |
| Text and signals | What is decoded, and at the right every signal heard |
| Transmit | The text to send, the macros, and the transmit buttons |
| The status line | Messages from SimpleDigi, and the engine's version |

The lines between the waterfall and the receive controls, and between the
text and the transmit area, can be dragged to give one part more room. So
can the line between the received text and the list of signals heard.

## The top bar

It has two lines. On the first, from left to right:

- **The lamp and the connection**: green when SimpleDigi is talking to its
  engine (the part that decodes and transmits), red when not. The text
  beside it says which engine.
- **The audio source button**: it shows where the audio comes from and
  whether it is running, such as "Sound card · running". Click it to
  choose: a TCI
  radio, a sound card, a recording, or to record and listen. See
  [Connecting your radio over TCI](connect-radio.md),
  [Using a sound card](sound-card.md) and
  [Recording and playing audio](recording.md).
- **● REC**: shown while the received audio is being recorded. Click it to
  stop.
- **I/Q swap** and **NB** (the noise blanker): only with
  [wideband IQ](iq-input.md).
- **The level meter and Gain**: how loud the audio reaching the decoder is.
  See [Setting receive and transmit levels](levels.md).
- **Log…**, **Contest…** and **Cluster…**, at the right: the windows of
  [the log](log.md), [contests](contest.md) and
  [the DX cluster](cluster.md).
- **Settings**, **Events** and **?**: the [Settings](settings.md) window,
  the [Events](events.md) window, and this help.
- **ON AIR**: lit while you transmit, or whenever the radio may be keyed.
  Point at it to see the transmit state in words.

In a narrow window the groups at the left go onto a line of their own.

On the second line:

- **Dial**: the radio's frequency in MHz, with the radio's mode (USB) and
  name beside it. Type a frequency and press Enter to tune the radio.
  With wideband IQ there is a second box, **Centre**. It reads
  "no radio" when SimpleDigi cannot reach the radio's controls.
- **The mode button**: click it, choose the family (BPSK, RTTY, Olivia…),
  then the mode. Beside it, buttons for the modes you used last, as many as
  fit.
- At the right end, five switches. **Scope** shows the
  [tuning scope](tuning.md), in the modes that have one. **RxID** listens
  for RSID and **TxID** sends it, **SigID** names the signals on the
  waterfall, and **Follow** moves the decoder to each new one: see
  [Signals heard](signals-heard.md).

## The yellow lines

These appear under the top bar only when needed, and go away by themselves
when the cause has gone.

| The line | What to do |
|---|---|
| A red bar: "RADIO STATE UNKNOWN" | The connection to the radio was lost while it was transmitting. Look at the radio now and unkey it by hand if needed. **ABORT** is on the bar. |
| "Monitor only" | This window can watch but not change anything, because it could not find the engine's key. Close it and start SimpleDigi again. |
| The audio is clipping | The receive level is too high. See [levels](levels.md). |
| The radio kept another filter, or did not follow a frequency change | The radio refused what SimpleDigi asked for: its VFO may be locked, or the filter width is fixed. Check the radio. |
| The carrier is outside the radio's filter | Your signal would be cut off by the radio's filter. Move the decoder towards the middle of the waterfall. |
| "RSID heard: …" with **Switch and tune** | A station announced its mode. See [Signals heard](signals-heard.md). |

## The waterfall

The radio's audio drawn as a picture: frequency across, time downwards, the
newest at the top. Signals are the bright stripes. The yellow lines mark
where the decoder is tuned and how wide its signal is. Tags above the
stripes name signals that SimpleDigi has recognised.

While you transmit, nothing is received: the waterfall then shows your own
signal as it is sent to the radio. See [Transmitting](transmit.md).

How to read it: [Reading the waterfall](waterfall-basics.md). How to tune
with it: [Tuning in a signal](tuning.md).

In RTTY, PSK, CW and a few other modes a small **scope** stands at the right
of the waterfall. It shows whether the signal is tuned in, in a picture and
in a line of words. See [The tuning scope](tuning.md#the-tuning-scope).

## The receive controls

The row under the waterfall: the decoder's frequency, the search arrows,
**QSY** (sound card mode only), **AFC**, **HOLD TX**, **REV**, **SQL** and its slider, the signal quality meter, and at
the right **View** and **Contrast**, which change only the picture. In the
middle, short reports from the modem appear now and then, such as the
signal-to-noise ratio, or a CW station's speed. All described in
[Tuning in a signal](tuning.md).

## The contact

The row for the station you are working: **Call**, **Name**, **QTH**,
**Loc** (their locator), **Sent** and **Rcvd** (the reports), **More ▾**
for the rest. **Call** turns green when you have never logged that station
and amber when you already have it on this band and mode. Under the row,
their country, zones, distance and bearing, and what your log already has
for them.

The buttons: **Look up**, **QRZ ↗**, **Log contact** and **Clear**. See
[The log](log.md) and [Looking up a call](lookup.md). The windows
**Log…**, **Contest…** and **Cluster…** are in the top bar. In contest mode a second row holds the
exchange you received.

## Text and signals

At the left, three tabs:

- **Receive**: the decoded text. See [Received text](receive.md).
- **Messages** and **Picture**: what some modes send besides plain text.
  See [Messages and pictures](messages-pictures.md).

At the right, two lists: **Heard**, the signals named by RSID and SigID,
and the **Signal browser**, the text of every PSK, RTTY or CW signal on
the waterfall at once. Both are in [Signals heard](signals-heard.md).

Drag the line between the two lists to give one of them more room.
**Undock** moves both into a window of their own, which you can put
anywhere, on a second screen for example; the received text then takes
the whole width. **Dock**, or closing that window, puts them back.

SimpleDigi remembers where each of its windows was and how big, the
dividers you moved, and whether the lists were undocked.

## Transmit

The text box, the **Macros ▾** button with the macro bank button beside it, the macro buttons, and at the
right **Unlock TX**, **TX**, **RX**, **Tune**, **ABORT** and the transmit
**Level**. Under the text box, a line that says what transmit is doing.
See [Transmitting](transmit.md) and [Macros](macros.md).

## The status line

At the bottom: a status message from the modem at the left, SimpleDigi's
latest notice in the middle (red when something went wrong), and the
engine's version at the right. Notices fade after a while; the
[Events](events.md) window keeps them all.

## Keys

| Key | What it does |
|---|---|
| **Escape** | Stops transmitting at once, from anywhere in the window |
| **Ctrl+T** | Starts transmitting the text box and what you type next |
| **Ctrl+R** | Sends what is left and returns to receive |
| **Ctrl+Enter** (**⌘+Enter** on a Mac), in the text box | Sends the text box and returns to receive |
| **F1** to **F12** | Run the twelve macros of the bank shown |

Each macro button shows its key, and the buttons are shaded in groups of
four, darker and lighter in turn, so F1 to F4, F5 to F8 and F9 to F12 are
easy to tell apart. The keys follow the bank shown: see
[Macros](macros.md#banks).

**On a Mac** the function keys change the brightness, the volume and so on
unless you hold **fn** as you press them. To use them without fn, open
System Settings, **Keyboard**, **Keyboard Shortcuts…**, **Function Keys**,
and turn on **Use F1, F2, etc. keys as standard function keys**.

F1 is a macro key here, not help. Use **?** or the **Help** menu for help in this window; in the
other windows F1 opens their help.
