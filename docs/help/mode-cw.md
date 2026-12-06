# CW

CW is Morse code. SimpleDigi reads it off the air and prints it, and sends
what you type as Morse. You need not know the code to make a contact,
though it helps to know what the program can and cannot read.

> A practised ear still beats any decoder on a weak or badly sent signal.
> SimpleDigi reads clean, steady Morse well. Expect gaps and wrong letters
> on weak signals, on a crowded band, and on Morse sent by hand with
> uneven timing.

## How SimpleDigi sends CW

SimpleDigi sends Morse as a **tone through the radio's sideband
transmitter**, the same way it sends every other mode. It does not key the
radio's CW key line.

- Keep the radio on **USB** (or its data mode), **not on its CW mode**.
- Your signal on the air is at the dial frequency plus the audio
  frequency you are tuned to. Tuned to 800 Hz on a dial of 14.050 000, you
  transmit on 14.050 800. The bottom scale of the waterfall and the line
  under the meter show the frequency on the air.
- Keep the transmit level low enough that the **ALC does not move**. An
  overdriven tone sends clicks and extra signals up and down the band. See
  [Setting receive and transmit levels](levels.md).

To answer a station, click it: you then transmit exactly where it is
sending, which is where it is listening.

## Receiving

1. Choose **CW** in the mode list.
2. Click the signal on the waterfall: a thin line broken into dots and
   dashes. Put the tuning mark right on it. **Zoom** helps.
3. Text prints after a few characters, once the decoder has measured the
   station's speed. The speed it measures is shown in the middle of the
   main window, such as `22 WPM`.

Faster than hunting by eye: the **Signal browser**, at the right, reads
every Morse signal on the waterfall at once, a line each, whatever their
speeds. Read down it for a CQ or a call you want and **click the line** to
tune to it. See [Signals heard](signals-heard.md).

In CW, tuning is by hand: **AFC** and **REV** have no effect. The
receive filter is narrow, so a signal 100 Hz off prints nothing. If a
station drifts, click it again.

What prints:

| You see | Meaning |
|---|---|
| `*` | A character the decoder could not read. Many of them: the signal is weak, mistuned, or unevenly sent. |
| `<BT>`, `<AR>`, `<SK>`, `<KN>`, `<AS>` | Prosigns, the procedure signals of Morse: a break, end of message, end of contact, "go ahead, only you", wait |
| Text run together, or split in odd places | The sender's spacing is uneven. Read it as best you can. |

### Getting more out of a poor signal

On the **CW** page of [Settings](settings.md):

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Receive filter width** | 150 Hz | How wide a slice the decoder listens to. Narrow it to 50 to 100 Hz when another station is close by. Widen it to 250 Hz for easier tuning on a quiet band. |
| **Narrow filter matched to your speed** | Off | Sets the filter from **Transmit speed**: very narrow and good for one weak station. Tune with care, and set your speed near the other station's first. |
| **Receive filter sharpness** | 512 samples | Sharper edges for a crowded band, at the cost of text a moment later |
| **Follow the other station's speed** | On | Leave on. Turn off only when noise makes the decoder's speed wander: it then reads at your **Transmit speed** only, so set that to the station's speed. |
| **Pattern-matching decoder** | Off | Try it on Morse sent by hand with a straight key or a bug, when the normal decoder prints run-together or broken letters |
| **Detector response to a rising signal** and **to a falling signal** | Medium | **Fast** for quick fading and fast Morse. **Slow** when static crashes print as stray letters. |
| **Mark for unreadable characters** | `*` | Choose **Nothing** for cleaner text, at the price of not seeing what was missed |
| **Show received text in lower case** (**All modes** page) | Off | Easier to read for some |

The radio's own narrow filter helps as well: 500 Hz or less keeps strong
neighbours out of the audio altogether.

### The signal browser in CW

- A line appears a few characters into a transmission, once the text is
  plainly Morse, and then shows it from its first character.
- Each line measures its own station's speed, from about 5 to 60 WPM, and
  measures it again after a pause, so an answer at another speed on the
  same frequency is read too.
- Words the decoder ran together are split again where every piece is
  something known: a callsign, a report, a number, or a common CW word or
  abbreviation (`CQSSK1XM` is shown as `CQ SS K1XM`). Anything else is
  left as it was read.
- Stations closer together than about 60 Hz share a line and spoil each
  other.
- A steady carrier gets no line, and neither does noise. If lines of
  nonsense do appear, slide the browser's **Squelch** to the right; slide
  it left to list weaker stations.
- It reads what the main decoder reads: clean, steady Morse. Weak signals
  and uneven hand sending come out with gaps.

With **Wideband IQ** on it covers the whole 9 kHz window: on a busy band
that is every station of a pile-up or a contest at a glance.

## Sending

Type as in any other mode and press **TX** (**Ctrl+T**). Capitals and lower case are
the same in Morse.

**Transmit speed**, on the **CW** page, sets how fast: 18 words a minute to
begin with. **Send at the speed of the station you answer**, or slower.
The speed shown while you receive tells you what that is. A station
calling at 15 WPM answered at 28 will not read you.

### Prosigns

Each prosign has a key. Type the key and the prosign is sent as one
character:

| Key | Prosign | Used for |
|---|---|---|
| `=` | BT | A break between thoughts |
| `>` | AR | End of message |
| `%` | SK | End of the contact |
| `+` | KN | Go ahead, named station only |
| `<` | AS | Wait |
| `~` | AA | New line |
| `&` | INT | Question follows |
| `{` | HM | Rarely used |
| `}` | VE | Understood |

The keys can be changed in **Keys for prosigns**. With **Show received
prosigns as their keys** on, received prosigns are shown the same way, `=`
for `<BT>`.

### Timing and spacing

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Use Farnsworth spacing** and **Farnsworth overall speed** | Off | Letters at full speed with longer gaps between them. For a learner or a slow operator: clear 18 WPM letters arriving at 10 WPM. |
| **Use Wordsworth spacing** and **Wordsworth word speed** | Off | Lengthens only the gaps between words, giving the other operator time to take each one in |
| **Dash to dot ratio** | 3 | Standard Morse. Leave it. |
| **Keying weight** | 0 | A little weight (0.05 to 0.1) makes dots longer and can help in noise. Most never change it. |

### A clean signal

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Edge time** | 4 ms | How gently each dot and dash starts and stops. Too short gives key clicks that disturb stations nearby. Raise it to 5 or 6 ms if clicks are reported. Above about 30 WPM keep it at 4 or lower, or the Morse sounds soft. |
| **Keying edge shape** | Raised cosine | Leave it |
| **Pause before the first character** | 4 ms | Time for the radio or an amplifier relay to switch to transmit. Raise it if the first dot is cut off. |
| **Silence at the end** | 4 ms | Raise it if the last dot or dash is cut off |

The remaining settings on the page turn single punctuation marks and
accented letters (Ä, Ö, Ñ and others) on and off, for reading and sending
languages that use them.

## A CW contact

A short contact, with what to type. Macros can hold all of it: see
[Macros](macros.md).

| Step | You send |
|---|---|
| Call CQ | `CQ CQ DE KC2RGW KC2RGW K` |
| Answer a CQ | `W1AW DE KC2RGW KC2RGW K` |
| Report and name | `W1AW DE KC2RGW = GM UR 579 579 = NAME CHRIS CHRIS = HW? W1AW DE KC2RGW +` |
| Finish | `W1AW DE KC2RGW = TNX QSO 73 > %` |

Use your own call for KC2RGW. `579` is the signal report: readability,
strength and tone.

## Your call in Morse after other modes

**Send my call in Morse after each transmission**, on the **All modes**
page, adds your callsign in Morse to the end of transmissions in any mode.
It is separate from the CW mode and has its own speed. See
[Transmitting](transmit.md).

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints | Tune exactly onto the signal with **Zoom**. Check **SQL** is not holding it back. |
| Mostly `*` and single E's and T's | The signal is too weak or too close to another. Narrow **Receive filter width**, and the radio's filter. |
| Letters run together or break apart | Uneven sending. Try **Pattern-matching decoder**. |
| The speed shown jumps about, and text with it | Turn **Follow the other station's speed** off, and set **Transmit speed** to the station's speed |
| Stations do not answer you | You may be off their frequency: click their signal again before you call. Check the radio is on USB, not on its CW mode. |
| You are told of key clicks, or of a second signal | Lower the transmit level until ALC shows nothing. Raise **Edge time** a little. |
| The first or last dot goes missing | Raise **Pause before the first character** or **Silence at the end** |

More help: [Troubleshooting](troubleshooting.md).
