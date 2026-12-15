# Signals heard: RSID, SigID and the signal browser

The right side of the main window helps with a busy band: which signals are
there, what mode each is in, and what they are sending. There are three
helpers, each switched on its own:

| Helper | What it does | Cost |
|---|---|---|
| **RSID** | Hears the short burst some stations send to announce their mode, and names it | Very little |
| **SigID** | Looks at the shape of each signal and guesses its mode, even with no RSID | More computer power; each name is a best guess |
| **Signal browser** | Decodes every PSK, RTTY or CW signal on the waterfall at once, a line each | Always on in PSK, RTTY, CW and JTTY |

## The Heard list

The upper list, **Heard · click to tune**, names the signals RSID and SigID
have found, the newest at the top:

```
14:32:07  RSID MFSK32        1500 Hz
14:31:50  OLIVIA-8/500 63%    820 Hz
```

Each line has the time it was heard, the mode, and the audio frequency
(with Wideband IQ, the frequency on the air).
SigID adds how sure it is, as a percentage. The same names appear as tags
on the waterfall: pink for RSID, light blue for SigID.

**Click a line, or a tag on the waterfall**, and SimpleDigi changes to that
mode and tunes to that signal.

A signal is listed once: a new report near the same frequency replaces the
old line. The list keeps the latest 40, and a line goes two
minutes after its signal was last named or read. SigID names a signal that
stays put again only after a few minutes (**Tag the same signal again
after**), so its line can go and come back.

## RSID

RSID (Reed-Solomon identifier) is a burst of about a second that a station
sends at the start of a transmission. It names the mode exactly. Many
programs send it for the less common modes, so it is worth listening for.

Two buttons at the top of the window, at the right end of the line with
the mode, turn it on and off: **RxID** listens for
RSIDs, **TxID** sends one at the start of each of your transmissions. They
are the settings **Listen for RSID** and **Send RSID at the start of each
transmission** in [Settings](settings.md).

Each RSID heard is listed under Heard and noted in the received text:

```
[RxID: MFSK32 at 1500 Hz, switched]
```

What happens next depends on where it was heard:

- **On the frequency you are tuned to** (within 100 Hz of it): the mode
  changes by itself, and you are centred on the station. This is how you
  follow a conversation that changes mode, as NBEMS nets do. It does not
  happen while you transmit.
- **Anywhere else**: a yellow line appears under the top bar.

```
RSID heard: MFSK32 at 1500 Hz      [Switch and tune]  [Ignore]
```

**Switch and tune** changes to that mode and tunes to the station.
**Ignore** dismisses it; it also goes by itself after 30 seconds.

Meanwhile the station **is read for you** where it is, without your own
mode or frequency changing (this needs **Listen for RSID across the whole
waterfall**, since otherwise only RSIDs on your own frequency are heard): its RSID line in the Heard list gets a second
line with the station's text, the newest at the right.

```
14:32:07  RSID MFSK32                     1000 Hz
    CQ CQ de K2ABC K2ABC pse k
```

So you can see whether it is a CQ, a net or a contact you care about before
you switch. The text greys when the station has sent nothing for 45 seconds
(or when it sends an end-of-transmission RSID), and the line goes two
minutes after its last text. Up to four stations are read like this at
once. The setting **Decode stations that send an RSID** turns it off; turn
it off on a slow computer.

With the radio's wide (I/Q) input and **Listen for RSID across the whole
waterfall** on, RSIDs are heard across the whole 9 kHz window, not only
the part your decoder is in. One outside that part is listed by its
frequency on the air.

Useful settings on the **RSID** page:

| Setting | When to change it |
|---|---|
| **Listen for RSID across the whole waterfall** | On to learn the mode of every station that sends one; off (the default) to hear only one close to where you are tuned |
| **Narrow RSID search width** | How close to your frequency an RSID must be to change the mode by itself: half this width either side (200 Hz gives 100 Hz either side) |
| **Only tag RSIDs, do not offer to switch** | On when the offers become a nuisance on a busy band |
| **Keep my frequency when switching for an RSID** | On to change only the mode |
| **Decode stations that send an RSID** | Off on a slow computer: RSIDs are then only listed and offered, not read |
| **RSID errors allowed** | **Tolerant** to catch weak or fading RSIDs, with a false one now and then. **Strict** if you are offered modes nobody sent. Normal suits most stations. |
| **Also send RSID at the end** | On so that a station that tuned in late can still switch to your mode. Needs **TxID** on. |
| **Stop listening for RSID after one is heard** | On to catch one RSID and then be left alone. Press **RxID** to listen again. |
| **Report end-of-transmission RSIDs** | On to be shown the special RSID some programs send when they finish. Few do. |
| **Report RSIDs only when offering a switch** | Leave it off. Together with **Only tag RSIDs, do not offer to switch** it hides every RSID. |

**Send RSID at the start of each transmission** (the **TxID** button) is on
the **All modes** page. Turn it on to announce your own mode to others. It
is not sent in CW, BPSK31 or RTTY, which everyone recognises.

A macro can turn RSID on and off: `<RXRSID:on>`, `<TXRSID:off>`. See
[Macro tags](macro-tags.md).

## SigID

SigID names signals by their look: how wide they are, how many tones, how
they move. It needs no help from the other station, so it names signals
that send no RSID. It is a guess: the percentage says how sure it is
compared with the next best mode, not a probability, and two modes that
look alike (Thor and DominoEX, say) can be confused at first.

Turn it on with the **SigID** button at the top of the window, beside
**RxID** and **TxID**, or on the
**Signal identification (SigID)** page of [Settings](settings.md). It is
not on at start, because it uses more of the computer's power.

A signal is named only after it has held the same answer for a while, and
then not again for 5 minutes. The one you are decoding is not named.

Some modes look the same on the waterfall: Olivia and Contestia of the same
size, MFSK16 and Contestia 16/250, MFSK64 and MFSK64L, Thor and DominoEX at
the same speed. SigID first tags such a signal with both names ("MFSK16 or
Cont-16/250"). When it cannot tell them apart by itself, it decodes the
signal briefly as each of them, out of sight, and keeps the one that gives
readable text: callsigns, CQ, a signal report, common words, or plain
sentences in any language. The signal is then tagged again with that one
name. This
takes 10 to 40 seconds for most of these modes and up to two minutes
for the slowest (Olivia 64/500, Thor Micro). On a weak signal it may not
decide; the tag then keeps both names, and it tries again two minutes later.

Once a station is settled this way, SigID **keeps reading it**, and its
line in the Heard list gets a second line with the station's text, the
newest at the right, as the signal browser shows PSK and RTTY:

```
14:33:12  MFSK16 71%                      1500 Hz
    CQ CQ de K2ABC K2ABC pse k
```

Read it for a CQ or a call you want, then click the line to tune to the
station and read it in the main window. The text greys when the station
has been gone for 20 seconds, and the line goes two minutes after its last
text. Up to four stations are read like this at once; a fifth is named but
not read. This works only for the look-alike modes above (Olivia,
Contestia, MFSK, Thor and DominoEX), and only for signals SigID had to
decode to tell apart: a station SigID names at once gets no text line.

With **Wideband IQ** on, SigID looks at the whole 9 kHz window, not only
around where you are tuned, and the Heard list shows each signal's
frequency on the air in kHz (`14071.20 kHz`) in place of an audio frequency.
[Follow](#follow) goes to a signal anywhere in the window.

| Setting | When to change it |
|---|---|
| **Smallest confidence to tag** | Raise it (to 40, say) if you see too many wrong names; lower it to see guesses on weak signals |
| **Tag look-alikes before they are told apart** | Off to see only names SigID is sure of |
| **Decode look-alikes to tell them apart** | Off on a slow computer: SigID then names fewer look-alikes, and no station gets a text line |
| **Tag the same signal again after** | Lower it to be reminded more often of a station that stays put |

## Follow

**Follow**, beside **SigID**, moves the decoder by itself to each new
signal SigID names, in its mode. It is for watching a band unattended, or
for finding out what is there.

It is careful not to pull you away from a contact. It does not move:

- while transmit is unlocked, by this window or any other;
- while the signal you are on still prints;
- for 10 seconds after any move, yours included;
- to a signal it has already followed.

Turning Follow on turns SigID on too. While it works, a line under the
Heard title says what it is doing.

## The signal browser

The lower list, **Signal browser (PSK, RTTY, CW, JTTY) · click to tune**, shows the
text of every PSK, RTTY or CW signal on the waterfall at once, a line each,
with its audio frequency. It works in the PSK modes, RTTY, CW and JTTY, in
the mode chosen in the mode list: in BPSK31 it reads BPSK31 signals only.

In CW each line follows its own station's speed, so a slow station and a
fast one are read side by side. A line appears once a few characters of
real Morse have been read, and starts with the first of them. See
[CW](mode-cw.md) for what it reads well and what it does not.

Read down it for a CQ, a call you want, or a net, and **click the line** to
tune the main decoder to it. A line goes away when its signal has been
quiet for 5 minutes. In PSK and RTTY the browser starts looking for new
stations in that spot after 15 seconds of quiet, and if a different station
turns up there, it takes over the line.

With **Wideband IQ** on, the browser covers the whole 9 kHz window, not only
the 3 kHz around where you are tuned, and each line shows the signal's
frequency on the air in kHz (`14070.15`) in place of an audio frequency.
Moving the window empties the list; it fills again within a few seconds.

### The browser's squelch

The **Squelch** slider above the list sets how strong a signal must be
before it gets a line. Slide it left to list weaker stations. Slide it
right if lines of nonsense appear: that is noise being read as text.

**Clear**, above the list, empties it. Stations still on the air are listed
again as they are read, so after moving the slider press it to see what
the new setting lets through.

It is separate from **SQL** beside the waterfall, which is for the one
station you are tuned to. PSK, RTTY and CW each keep their own value (PSK
starts at -3, RTTY at -12, CW at 12). JTTY has no squelch: it lists what it
decodes.

PSK starts at the bottom of the slider, so the browser lists stations down
near the noise: a BPSK31 or QPSK31 station 12 dB under the noise (measured
in 2500 Hz) still gets a line with most of its text, and so does a BPSK63,
QPSK63 or PSK125R station 10 dB under, a BPSK125 or QPSK125 station 8 dB
under. A QPSK31 station 14 dB under is still listed, with part of its text.
Other modes' signals, RTTY, MFSK, Olivia and the rest, are told apart by
their shape and are not listed as PSK; on a busy band a few short lines of
nonsense can still appear, and raising the slider a little removes them.

A new PSK station's line starts with its first words, even when it is weak.
Finding a station takes a second or two, so when the browser finds one it
goes back over the last few seconds of audio and reads them first: the call
at the start of a CQ is not lost. A word or two of nonsense, usually `e` and
spaces, can come before the text while the station sends its opening tone.

RTTY starts at the bottom of the slider too. A 45-baud station 9 dB under
the noise (in 2500 Hz) gets a line with most of its text, one 12 dB
under about half: nearly as much as the decoder reads when tuned to it. A
strong station that fades up and down prints most of its text too. Several stations side by side are listed each on its own line.
A line starts about two seconds after its station does. Signals of other
modes, and FSK at another speed (75-baud RTTY, NAVTEX), are told apart by
how RTTY switches between its two tones, and are not listed. A weak station
right beside a much stronger one can be missed. In RTTY the slider makes no
difference below about -3; raise it to list only the stronger stations.

CW starts at 12. A station sending at 18 WPM 9 dB under the noise (in
2500 Hz) gets a line with nine tenths of its text, one 12 dB under about
half: as much as the decoder reads when tuned to it, and a little more at 12 WPM;
at 35 WPM about 2 dB more is needed. A station that drifts is followed, and
a steady carrier beside a station does not hide it. Below 11 the browser
starts to list noise as lines of E, T, I and A; leave it at 12 unless you
want only the stronger stations.

### Reporting to PSK Reporter

Tick **Report these to PSK Reporter**, above the list, and the calls read
in the browser go to [PSK Reporter](online.md#psk-reporter) too: every
station it lists, not only the one you are tuned to. With **Wideband IQ**
on that is every station of the chosen mode across 9 kHz.

- A call is reported when the station sends it **twice** after DE, CQ or
  QRZ, as in `CQ CQ de K2ABC K2ABC`: the same rule as for the station you
  are tuned to. It is reported on the line's own frequency.
- The browser's copy is rougher than the main decoder's. When the band is
  noisy and the lines fill with nonsense, **untick it**, so that no wrong
  call reaches the map. Raising the **Squelch** helps too.
- It can be ticked only while reporting is on: press **Log…**, then
  **Online…**, and tick **Report the stations I hear to PSK Reporter**. It starts unticked, and works at
  once. The Online window has the same switch.
- In CW a line whose words run together (`CQDEK2ABC`) reports nothing:
  the call must stand as a word of its own.

On the **All modes** page of [Settings](settings.md):

| Setting | What it does |
|---|---|
| **Scanner channels** | PSK and RTTY: how many 100 Hz slots one scanner watches, from the lowest audio frequency up. 30, the most, covers 3000 Hz: the whole of an ordinary waterfall. With **Wideband IQ** on, several scanners work side by side and cover the whole 9 kHz window, so there is no need for more: leave it at 30. CW does not use it: it watches everything between the lowest and highest audio frequency. |
| **Clear scanner text after** | How long a quiet signal's line stays |
| **Lowest audio frequency for a signal** | Where the browser starts |

The **PSK**, **RTTY** and **CW** pages each have a **Signal browser
squelch**: the same as the Squelch slider above the list.

## When it does not work

| What happens | Try this |
|---|---|
| The Heard list stays empty | RSID and SigID are both off: turn on **SigID**, or **Listen for RSID** in Settings |
| RSID is on, but stations you know send one are not heard | Turn on **Listen for RSID across the whole waterfall**, or tune closer to them |
| SigID names a signal wrongly | Raise **Smallest confidence to tag**; check the mode by eye with [Reading the waterfall](waterfall-basics.md) |
| **SigID** and **Follow** cannot be pressed | This window is in monitor-only mode; see [A tour of the main window](main-window.md) |
| The signal browser is empty | It works only in PSK, RTTY, CW and JTTY, and only for signals in the chosen mode |
| The decoder keeps jumping | **Follow** is on. Turn it off. |

More help: [Troubleshooting](troubleshooting.md).
