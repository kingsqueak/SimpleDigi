# RTTY

RTTY (radio teletype, said "ritty") is the oldest keyboard mode still in
daily use, and the mode of the big keyboard contests and of DX
expeditions. It switches between two tones, called **mark** and **space**.
It is fast to work, with short exchanges and quick turns, and every
program and radio understands it.

It has no error correction: noise prints as wrong letters. What it sends
is limited to capital letters, figures and a few signs.

## The standard setting

Nearly all amateur RTTY uses one setting, and SimpleDigi starts with it:

| | Standard | Setting on the **RTTY** page |
|---|---|---|
| Speed | 45.45 baud, about 60 words a minute | **Speed (baud)** |
| Shift (the gap between the tones) | 170 Hz | **Shift** |
| Characters | 5-bit Baudot | **Character code** |
| Stop bits | 1.5 | **Stop bits** |

When RTTY is chosen, the middle of the main window shows the speed and
shift in use, as `45.45/170`. If that is what it says, you are set for
contests and ordinary contacts. Change these only to read something
unusual:

| To read | Set |
|---|---|
| Some European stations and news broadcasts | Speed **50**, shift **170 Hz** |
| Weather broadcasts on shortwave | Speed **50**, shift **Custom** and **Custom shift** 450 Hz |
| A fast amateur contact | Speed **75**, shift **170 Hz** |
| An ASCII station | Character code **7 (ASCII)** or **8 (ASCII)**, usually speed **110** |

Put them back afterwards: with the wrong speed or shift nothing prints.

## Tuning

An RTTY signal is two lines on the waterfall, 170 Hz apart, flickering from
one to the other. The two yellow lines of the tuning mark are the same
distance apart: **put one on each line**. The decoder's frequency is the
middle between the tones.

- **Click between the two lines.** AFC pulls the decoder the last few
  hertz.
- **Watch the scope**, at the right of the waterfall. It says "Tuned in"
  when you are there. See [The tuning scope](tuning.md#the-tuning-scope).
- **◀** and **▶** jump to the next RTTY signal below or above.
- The **Signal browser**, at the right, reads every RTTY signal on the
  waterfall at once. Click a line to tune to it. In a contest it shows who
  is calling CQ across the whole of the radio's filter. See
  [Signals heard](signals-heard.md).

## Upside down: REV

The two tones can arrive swapped, when the other station uses the other
sideband or has its tones reversed. A swapped signal is tuned perfectly
and prints rubbish.

The tuning scope tells you when it sees this: **Upside down: press REV**,
in amber.

Press **REV**. If the rubbish turns into text, leave it on for that
station, and turn it off afterwards.

With the radio on **USB** and **REV** off, SimpleDigi sends and receives
the way most stations expect. If every station prints rubbish until you
press REV, the radio is on LSB: change it to USB.

## Letters and figures

Baudot has only 32 codes, so each is used twice: once as a letter and once
as a figure or sign. A special code switches between the two sets. When
noise destroys that code, text comes out in the wrong set:

| You see | It was |
|---|---|
| `TOO` | `599` |
| `QWERTYUIOP` | `1234567890`, in the same order |

So `UE TOO PPQ` is `73 599 001`. Two settings deal with it, and both are
on to begin with:

| Setting | What it does | When to change it |
|---|---|---|
| **Return to letters after a space (receive)** | After each space, reading goes back to letters. A lost switch code spoils one word, not the rest of the line. | Turn off if figures after a space print as letters, such as `599 599` showing as `599 TOO`: that station does not resend the figures code after a space. |
| **Return to letters after a space (send)** | Sends the switch code with every space, so your figures read correctly at any station | Leave on |

Contesters often send an exchange with hyphens, `599-001-001`, so that no
space comes between the figures.

## Receiving well

| Setting or switch | Usual | What it does, and when to change it |
|---|---|---|
| **AFC** (main window) | On | Holds the decoder on a station a little off frequency. Turn it off in a contest pile-up, when it wanders between callers. |
| **How fast the receiver follows drift** | Normal | **Slow** for weak, noisy signals. **Fast** for a station that drifts quickly, or when tuning quickly across a band. |
| **SQL** (main window) | Your choice | RTTY prints noise as random letters between overs. Turn it on to hide them. Turn it off to dig out a weak station. |
| **Find whole characters** | On | The receiver judges each character as a whole (start, letter and stop) and keeps in step with the station from one character to the next. Weak and fading stations copy better; the text comes about half a character later. The signal browser reads its lines the same way. Turn off only to compare with the older receiver. |
| **Tones used for decoding** | Both tones | When one tone fades away, or a carrier sits on it, read from the other: **Mark tone only** or **Space tone only**. Put it back afterwards. |
| **Show the real mark and space on the scope** | On | The tuning scope draws the tones as they arrive, so a tuning or shift error shows. Off draws a tidier picture that only shows which tone is on. |
| **Show received text in lower case** (**All modes** page) | Off | RTTY is all capitals. Lower case is easier on the eye over a long contest. Only changes what you see. |

## Sending

RTTY is full power all the time while it transmits, unlike speech. Run the
radio at **half its rated power or less** unless it is made for continuous
duty, and keep the ALC still. See
[Setting receive and transmit levels](levels.md).

What you type is sent in capitals. A character Baudot does not have is not
sent.

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Letters codes sent at the start** | 2 | A short lead-in so the other decoder locks on before your text. Raise it to 3 or 4 if stations miss your first word. |
| **Start new lines automatically** and **Line length** | On, 72 | Breaks a long line so it does not run off the other station's screen or printer |
| **Send an extra carriage return at line ends** | Off | Only for a station printing on a mechanical teleprinter |
| **Fade RTTY transmissions in and out** | Off | Turn on if your amplifier or ALC kicks, or you are told of clicks, at the start and end of a transmission |
| **Parity bit (ASCII only)** | None | Only when an ASCII station uses parity |

When you stop typing, the transmitter stays on and sends an idle signal.
Press **RX**, or end each macro with `<RX>`.

## In a contest

RTTY contests are won on short, exact transmissions.

- Keep the standard setting: `45.45/170`.
- **Use macros for everything**: the CQ, the exchange, the thanks. Start
  each with a new line and end it with a space and `<RX>`, so your text
  stands clear of the noise before and after it on the other screen. See
  [Macros](macros.md).
- Send the other station's call and your exchange once. Send your own call
  twice when you answer a CQ in a crowd.
- Double-click a call in the receive pane to put it in the contact bar, and
  see [Contests](contest.md) for the serial number, the exchanges, the
  check for stations already worked, and the Cabrillo file.
- Use the radio's narrow filter (500 Hz or less) when you stay on one
  station, and a wide one with the signal browser when you hunt across
  the band.

Outside contests, RTTY is found just above the PSK frequencies: 14.080 to
14.100 MHz, 7.040 to 7.050 MHz (7.080 to 7.100 in the Americas), and in the
same place on the other bands.

## When it does not work

| What happens | Try this |
|---|---|
| A well-tuned signal prints rubbish | **REV**. If not that, the speed or shift is not standard: compare the gap between the two lines with the yellow marks. |
| Figures where letters should be, or the other way round | Normal after a burst of noise; it clears at the next space. If it happens all the time, see "Letters and figures" above. |
| Random letters between transmissions | Turn **SQL** on |
| Text breaks up when one line fades on the waterfall | **Tones used for decoding**: choose the tone that stays |
| Stations miss the start of your transmission | Raise **Letters codes sent at the start**, and start macros with a new line |
| The decoder slides away to another station | Turn **AFC** off, and tune by eye |
| The radio gets hot, or its power drops during a long transmission | Lower the power. RTTY is continuous. |

More help: [Troubleshooting](troubleshooting.md).
