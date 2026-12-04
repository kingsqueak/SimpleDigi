# What SimpleDigi is

SimpleDigi is a program for the keyboard digital modes of amateur radio:
PSK31, RTTY, CW, Olivia, MFSK and many more. It turns the sounds your radio
receives into text on the screen, and the text you type into sounds your
radio sends. You chat with other stations by typing.

It was made for radios that are run from a computer program (SDR radios),
and it works with any radio that has a sound card connection as well.

## What you need

- **A radio and an antenna** you are licensed to transmit with. To only
  listen, a receiver is enough.
- **A way to get the radio's audio in and out of the computer**, one of
  the two below.
- **Your callsign**, which you type in once.

| Connection | What it is |
|---|---|
| **TCI** | A radio program that speaks TCI, such as SimpleHPSDR or ExpertSDR3. One network connection carries the audio, the frequency and the transmit switch. See [Connecting your radio over TCI](connect-radio.md). |
| **Sound card** | The radio's own USB audio, or an interface box between the radio and the computer. See [Using a sound card](sound-card.md). |

You can also try the program with no radio at all: it can play a recording
(a WAV file) as if it came from a radio. See
[Recording and playing audio](recording.md).

## The two parts of the program

SimpleDigi is a window and an **engine**. The engine does the decoding and
talks to the radio; the window shows you what it does. The window starts the
engine by itself, so you do not have to think about it. The dot at the top
left of the main window is green when the two are connected.

## Where to start

Do these in order the first time:

1. Tell SimpleDigi who you are: click **Macros ▾** below the text box at the
   bottom, choose **Station details for macros…** and fill in your callsign,
   name, QTH and locator. The ready-made macros (CQ, Answer, 73 and the
   others) send them for you.
2. Connect your radio: [over TCI](connect-radio.md) or
   [through a sound card](sound-card.md).
3. [Set the receive and transmit levels](levels.md). This is what keeps your
   signal clean, so do not skip it.
4. Learn to [read the waterfall](waterfall-basics.md).
5. Make [your first contact](first-contact.md).

> Transmit is locked every time SimpleDigi starts. Nothing can key your radio
> until you press **Unlock TX**, and **Escape** stops a transmission at once.

## Good to know

- Every setting has a sensible value to begin with. You can make contacts
  without opening **Settings** at all.
- If you used fldigi or TCIdigi before, the **Settings** window can bring
  your settings over, and **Macros ▾** can import your macros.
- Help for the window you are in opens with its **?** button. See
  [Using this help](using-help.md).
