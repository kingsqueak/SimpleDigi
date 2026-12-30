# Tuning in a signal

To decode a station, the decoder must sit on its signal, in the right
mode. This topic covers every way of putting it there, and the switches
that help it stay: **AFC**, **SQL** and **REV**.

Two things are tuned, and they are different:

- **The radio**, with its own dial or the frequency box at the top of the
  main window. That decides which few kilohertz of the band you see.
- **The decoder**, inside the waterfall. That decides which signal among
  them you read. This is what "tuning" means in the rest of this topic.

## The marks on the waterfall

| Mark | Meaning |
|---|---|
| Yellow triangle at the top | The decoder's frequency, the **carrier** |
| Two yellow lines and a light band between them | How wide the mode's signal is. A signal fits between them when you are tuned. |
| A green dashed line | Where the modem has actually found the signal, when that differs from the carrier (AFC at work) |
| A red line marked TX | Where you will transmit, while **HOLD TX** is on (see below) |
| Coloured tags | Signals SimpleDigi has named. See [Signals heard](signals-heard.md). |

Hold the pointer over the waterfall to see the frequency under it, in
audio hertz and, when the radio's dial is known, on the air.

## Ways to tune

| Do this | What happens |
|---|---|
| Click a signal | The decoder moves there. In PSK it moves onto a signal near the click by itself. |
| **Shift**+click | The decoder goes exactly where you clicked, and nowhere else. Use it to pick a clear spot for a CQ. |
| Turn the mouse wheel over the waterfall | The decoder moves 10 Hz a step; with **Shift**, 1 Hz |
| Type in **Carrier** and press Enter | The decoder goes to that audio frequency, in hertz |
| **◀** or **▶** | Jumps to the next signal below or above. Works in PSK, RTTY and SCAMP; the other modes stay where they are. "No signal found" in the status line means there is none that way. |
| Click a tag, or a line in **Heard** | Changes to that signal's mode and tunes to it |
| Click a line in the **Signal browser** | Tunes to that PSK, RTTY or CW signal |
| A spot in the [Cluster](cluster.md) window | Retunes the radio and sets the mode |

With [wideband IQ](iq-input.md) the box is called **Frequency** and holds
the frequency on the air in MHz, not audio hertz. Everything else works the
same.

> The carrier is the audio frequency of the signal's reference, not always
> its middle. For most modes it is the middle; for JTTY it is the lowest
> tone, as in WSJT-X.

## The tuning scope

In some modes a small scope stands at the right of the waterfall. The line
of words under it tells you where you stand: green is good, amber means do
something, grey means no signal. **Scope**, in the mode box at the top,
hides it and brings it back; modes without a scope do not show the button.

**RTTY** draws a cross. One arm is the high tone and the other the low one.

| You see | It means | Do this |
|---|---|---|
| An upright cross, green, "Tuned in" | You are on the signal | Nothing |
| "Upside down: press REV", amber | RTTY only: the signal's two tones are the wrong way round, so a well tuned signal prints rubbish. It happens on the other sideband, or when the other station sends reversed | Press **REV** beside the waterfall. The line clears within a few seconds. |
| The cross leans, amber, "Tune lower" or "Tune higher" | You are a few hertz off | Move the marker on the waterfall the way the arrow points, towards the dot on the bar under the scope. Or turn **AFC** on and it does it for you. |
| "A little high: AFC is moving onto it" | AFC is correcting | Wait a second or two |
| Grey, "No RTTY signal here" | The decoder is not on an RTTY signal | Click between the signal's two lines on the waterfall |

The bar under the cross is the same thing as a meter: the mark in the
middle is your decoder, the dot is the signal. The green stretch is close
enough. The scope reads up to about 20 Hz either side; further off than
that, tune by the waterfall first.

Only one arm shows while the other station is idle: it sends one tone
until it types. That is normal.

**PSK** draws a circle with marks on it: two for BPSK, four for QPSK, eight
for 8PSK. Each dot is one symbol.

| You see | It means | Do this |
|---|---|---|
| Dots on the marks, green, "Locked on" | Tuned, and the signal is good | Nothing |
| Dots wandering round the circle, amber | Off tune, or too weak to hold | Click the middle of the signal again; leave **AFC** on |
| Grey, "No signal locked" | Nothing to decode here | Click a signal on the waterfall |

**CW, MFSK, THOR, DominoEX and Throb** draw the signal against time: in CW,
the dots and dashes as the decoder hears them. There is no verdict in
words for these; tune them by the waterfall.

## Choosing the mode

Pick it from the mode list at the top. The buttons beside the list are the
modes you used last: one click changes back. A wrong mode prints rubbish or
nothing, however well you tune. If you do not know the mode, see
[Reading the waterfall](waterfall-basics.md) and
[Signals heard](signals-heard.md), which can name it for you.

## AFC: follow the signal

**AFC** (automatic frequency control) keeps the decoder on a signal that
drifts, as many do, a few hertz over a contact. Leave it **on** for almost
everything.

In **CW** and **MFSK** it also finds the station for you: click near the
signal and the decoder moves onto it once it has heard enough of it (see
[CW](mode-cw.md) and [MFSK](mode-mfsk.md) for how near).

Turn it off when:

- two signals are very close and AFC keeps sliding onto the wrong one;
- you are calling CQ on a clear spot and want the decoder to stay put while
  you wait (or use **HOLD TX**, below, and leave AFC on);
- a mode with very narrow tones prints worse with it (rare).

How fast AFC follows in RTTY is a setting on the RTTY page of
[Settings](settings.md).

## QSY: move a signal to the sweet spot (sound card)

When using a sound card, a **QSY** button appears to the left of **AFC**.
With CAT rig control connected (**Settings → Rig Control**), clicking
**QSY** shifts the radio's dial and moves the decoder so the tuned signal
lands on your **Sweet spot** audio frequency (**Settings → All modes**,
1500 Hz by default) without changing its frequency on the air. Without CAT
connected, the button stays visible but disabled.

Right-click **QSY** to return to the previous dial frequency and carrier.
If **HOLD TX** is on, the held transmit frequency shifts by the matching
amount to stay on the same frequency on the air (or QSY refuses if that
would move it outside the passband).

## HOLD TX: stay on your own frequency

Normally you transmit where the decoder is, so when AFC follows a station
your transmit frequency follows too. That is right when you answer
someone. When **you** called CQ it is not: a station that answers a few
hertz off (a radio slightly off calibration) would pull you off your own
frequency, and the next station after them would pull you again.

Press **HOLD TX** next to AFC to keep your transmit frequency where it is
at that moment. From then on AFC, clicks on the waterfall and the search
arrows move only the receiver. A red line marked **TX** on the waterfall
shows where you will transmit. Press it during a transmission and it holds
the frequency you are sending on.

Press it again to go back to transmitting where you receive. It is let go
by itself when you change to another audio source, and, with an IQ
source, when the window moves so far that your held frequency is no longer
in it.

## SQL: squelch

With **SQL** on, text prints only while there is a signal. Without it,
noise prints as a stream of random letters between overs.

The slider beside it sets how good the signal must be. The meter to its
right shows the signal quality the modem measures, from 0 to 100; it turns
green while the squelch is open (text may print).

SimpleDigi also measures the noise itself (with an IQ radio, across the
whole 9 kHz window) and, in the PSK modes (BPSK, QPSK, 8PSK, PSK-R and the
multi-carrier ones), DominoEX and THOR 8 and faster (but not THOR25x4), prints only while it
hears a signal above that noise where you are tuned. It hears signals
below what these modes can decode, so it costs you no weak stations, and
noise alone prints nothing even with the slider at its usual place. The
other modes keep their own squelch: they decode so far below the noise
that this test would miss stations they can copy. In QPSK this also lets
the squelch open on a signal as weak as a BPSK one. **Squelch waits for a
signal** on the **All modes** page of [Settings](settings.md) turns this off.

| What you see | Do this |
|---|---|
| Random letters between overs | Turn **SQL** on, or move the slider right |
| A weak station prints in bursts, or not at all, with SQL on | Move the slider left until the meter turns green on its signal |
| Nothing prints, though the signal looks strong | Check the meter: if it stays grey, the squelch is set too high, or the mode is wrong |

Beside the meter is the frequency the modem is tracking, and the frequency
on the air when the radio's dial is known.

## REV: reverse

**REV** swaps the high and low tones. It matters for modes that send on two
or more tones, RTTY above all: if the station is on the other sideband from
the one you expect, its text prints as rubbish, and **REV** turns it into
text. Try it when an RTTY signal is well tuned and still makes no sense.

PSK does not need it. Leave it off unless a signal needs it, and turn it
off again afterwards.

## The reports in the middle

Between the receive controls and the view buttons, the modem shows short
reports now and then: the signal-to-noise ratio, PSK's IMD (how clean the
signal is), a CW station's speed in WPM, and the like. They fade after a
while (15 seconds unless set otherwise on the **All modes** page of
[Settings](settings.md)). Beside the meter, the width of the mode's signal
in hertz.

## The view

**View**, **Zoom** and **Contrast** change only the picture, never what is
decoded. See [Reading the waterfall](waterfall-basics.md).

## When tuning does not work

| What happens | Try this |
|---|---|
| The click lands beside the signal | Use **Zoom** to see it better, then click again, or **Shift**+click on its middle |
| The decoder will not go below or above a certain frequency | The lowest and highest audio frequencies are set on the **All modes** page of [Settings](settings.md). They keep your signal inside the radio's filter. |
| The decoder slides off onto a neighbour | Turn **AFC** off, tune again, and turn it back on when the neighbour has gone |
| Rubbish prints | Wrong mode, or **REV** needed (RTTY), or the signal is too weak |
| The decoder moves by itself | **Follow** is on in the **Heard** list. See [Signals heard](signals-heard.md). |

More help: [Troubleshooting](troubleshooting.md).
