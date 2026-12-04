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
| Click a line in the **Signal browser** | Tunes to that PSK or RTTY signal |
| A spot in the [Cluster](cluster.md) window | Retunes the radio and sets the mode |

With [wideband IQ](iq-input.md) the box is called **Frequency** and holds
the frequency on the air in MHz, not audio hertz. Everything else works the
same.

> The carrier is the audio frequency of the signal's reference, not always
> its middle. For most modes it is the middle; for JTTY it is the lowest
> tone, as in WSJT-X.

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

Turn it off when:

- two signals are very close and AFC keeps sliding onto the wrong one;
- you are calling CQ on a clear spot and want the decoder to stay put while
  you wait;
- a mode with very narrow tones prints worse with it (rare).

How fast AFC follows in RTTY is a setting on the RTTY page of
[Settings](settings.md).

## SQL: squelch

With **SQL** on, text prints only while there is a signal. Without it,
noise prints as a stream of random letters between overs.

The slider beside it sets how good the signal must be. The meter to its
right shows the signal quality the modem measures, from 0 to 100; it turns
green while the squelch is open (text may print).

| What you see | Do this |
|---|---|
| Random letters between overs | Turn **SQL** on, or move the slider right |
| A weak station prints in bursts, or not at all, with SQL on | Move the slider left until the meter turns green on its signal |
| Nothing prints, though the signal looks strong | Check the meter: if it stays grey, the squelch is set too high, or the mode is wrong |

Under the meter is the frequency the modem is tracking, and on the air when
the radio's dial is known.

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
