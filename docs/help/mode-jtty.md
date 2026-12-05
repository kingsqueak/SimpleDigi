# JTTY

JTTY is a new keyboard mode from the makers of WSJT-X, first seen in the
WSJT-X 3.3 test versions. It is meant to be used like RTTY: you type, the
other station reads, in a chat or a contest. It adds what RTTY lacks:
strong error correction, in a signal only 125 Hz wide.

> JTTY is still being developed. SimpleDigi follows **WSJT-X
> 3.3.0-beta11**, and the mode has changed between test versions. If a
> station using a newer or older WSJT-X cannot read you, or you it, that
> is the likely cause.

## What it is like

| | JTTY | Compared with |
|---|---|---|
| Width | 125 Hz: four tones 31 Hz apart | RTTY takes about 250 Hz |
| Errors | A piece of text arrives right or not at all | RTTY and BPSK31 print wrong letters in noise |
| Weak signals | Reads signals at the level of the noise and below | RTTY needs a clearly visible signal |
| Speed | About 30 words a minute for plain text; callsigns and contest exchanges go much faster | RTTY is 60 words a minute |
| Timing | None. Transmit when you like, for as long as you like. | FT8, where everyone transmits on a 15 second clock |
| Characters | Capitals, figures and common signs | Like RTTY |

Text goes out in **frames** of a little under two seconds. A frame carries
five characters of plain text, or one whole item of a contact: a callsign
with CQ or a call, a locator, a report with a serial number, or a stock
phrase such as `TU`, `QRZ?` or `AGN?`. That is why a contest exchange is
quick and a long chat is slower.

So text appears on the other screen **five characters at a time**, every
two seconds, not letter by letter.

## Receiving

Choose **JTTY** in the mode list. There is nothing to tune in order to
read: SimpleDigi decodes **every JTTY signal on the waterfall at once**.

What is heard goes to three places:

| Where | What it shows |
|---|---|
| The **Signal browser**, at the right | A line for each signal, with its audio frequency. Click a line to tune to that station. |
| The **Messages** tab | Every message from every station, with its frequency and S/N. A message still arriving is updated in place. See [Messages and pictures](messages-pictures.md). |
| The **Receive** pane | Only the station you are tuned to: the one within 50 Hz of your tuning mark. This is your contact. |

To work a station, click its line in the signal browser, or its signal on
the waterfall. Its text then prints in the receive pane, a line for each
message.

On the waterfall a JTTY signal is a narrow band of four tones close
together, stepping slowly from one to the next.

What you may see in the text:

| You see | Meaning |
|---|---|
| ` ... ` in the middle of a line | A frame was lost to noise or fading. About five characters are missing there. |
| A line that stops short | The signal faded out, or the station stopped, before the end of the message |
| An S/N below zero, such as -8 | Normal. S/N is measured the WSJT-X way, against the noise in a whole 2500 Hz, so a signal weaker than that noise still reads. |

> The tuning mark shows the lowest of the four tones at its left edge, as
> WSJT-X gives frequencies. A station WSJT-X shows at 1500 Hz is at
> **Carrier** 1500 here.

**AFC**, **SQL** and **REV** have no effect in JTTY.

## Sending

Type and press **TX**, as in any mode. What is different:

- **Whole words go out.** SimpleDigi waits for the space at the end of a
  word before sending it, so a word is not split across frames while you
  are still typing it. A word left unfinished for a second and a half is
  sent as it is.
- **While you think, it idles.** With nothing to send, the transmitter
  stays on and sends idle frames, which receivers do not show. After about
  a minute of that, the transmission ends by itself.
- **RX** ends the transmission after the frame going out, so it can take up
  to two seconds. Text sent with **Ctrl+Enter** returns to receive by itself
  when it has all gone.
- **Capitals.** Lower case is sent as capitals. A character JTTY does not
  have is sent as `#`.
- **Long text is split.** A message holds up to 80 characters. SimpleDigi
  ends one at a word and starts the next, and the other station sees a new
  line.

JTTY is full power all the time while it transmits, like RTTY. Run the
radio at half its rated power or less, and keep the ALC still. See
[Setting receive and transmit levels](levels.md).

## A contact

Like an RTTY contact, with shorter transmissions. Macros hold all of it:
see [Macros](macros.md).

| Step | You send |
|---|---|
| Call CQ | `CQ KC2RGW` |
| Answer a CQ | `W1AW KC2RGW` |
| Report and name | `W1AW 599 NAME CHRIS` |
| Finish | `W1AW TU 73` |

Use your own call for KC2RGW. Keep to short, standard pieces where you
can: a callsign or a report travels in one frame, and gets through when
plain words would not.

Contacts are logged as mode MFSK, submode JTTY, which is what WSJT-X
writes.

## In a contest

**Contest exchanges**, on the **JTTY** page of [Settings](settings.md),
tells JTTY what kind of numbers and places you send, so each goes in one
frame:

| Choice | Use it for | Example |
|---|---|---|
| **None** | Everything else. Serial numbers keep their leading zeros. | `599 001` |
| **ARRL RTTY Roundup** | A report with a serial number, or with a state or province | `599 005`, `599 NH` |
| **ARRL Field Day** | Class and section | `1D EMA` |

Choosing the contest in the **Contest…** window sets it for you. See
[Contests](contest.md).

## Settings

On the **JTTY** page of [Settings](settings.md):

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Look for signals from** and **Look for signals up to** | 200 and 2800 Hz | The part of the waterfall searched for JTTY signals. Set them to your radio's filter. Narrow them if part of the band is full of other modes. |
| **The station you work: within** | 50 Hz | How far from your tuning mark a signal may be and still print in the receive pane. Raise it to 100 Hz for a station that drifts or answers off frequency. Lower it to 20 Hz when a neighbour's text gets mixed into your contact. |
| **Contest exchanges** | None | See "In a contest" above |

## When it does not work

| What happens | Try this |
|---|---|
| Signals show in the signal browser, but nothing in the receive pane | You are not tuned to any of them. Click a line in the browser. |
| Two stations' lines are mixed in the receive pane | They are within 50 Hz of each other. Lower **The station you work: within**. |
| A JTTY signal is on the waterfall but nothing decodes | It may be outside **Look for signals from** and **up to**, or the station runs a different test version of WSJT-X |
| Lines with ` ... ` in them | Frames are being lost: the signal is at the limit. Nothing to set; ask for a repeat. |
| The other station sees your words late | Normal: a frame takes two seconds, and a word waits for its space. End what you type with a space or **Enter**. |
| The transmission ended while you were thinking | It idled for a minute. Press **TX** again. |
| WSJT-X stations do not read you | Check the versions match (3.3.0-beta11), and that you are on the frequency they are listening on |

More help: [Troubleshooting](troubleshooting.md).
