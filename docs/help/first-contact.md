# Your first contact

From finding a station to logging the contact, step by step, in PSK31. It
is the most used keyboard mode, it is narrow, and it works with low power.
Everything here carries over to the other modes.

## Before you start

- The radio is connected and the waterfall is moving
  ([TCI](connect-radio.md) or [sound card](sound-card.md)).
- The [levels](levels.md) are set.
- Your callsign and name are filled in: **Macros ▾**, then **Station details
  for macros…**

## 1. Go where the stations are

Tune the radio to a PSK31 frequency, in USB. With a radio SimpleDigi can
tune, type the frequency in the box at the top and press Enter.

| Band | Dial frequency (MHz) | Best |
|---|---|---|
| 80 m | 3.580 | Evening and night |
| 40 m | 7.070 (7.040 in Europe) | Day and evening |
| 30 m | 10.142 | Most of the day |
| 20 m | 14.070 | Daytime. The busiest; start here. |
| 15 m | 21.070 | Daytime, when the band is open |
| 10 m | 28.120 | Daytime, when the band is open |

Then choose the mode: click the mode button at the top of the window, then
**BPSK**, then **BPSK31**. The modes you used last are also there as buttons beside it,
when the window is wide enough to show them.

## 2. Find a station and read it

Look for narrow stripes on the waterfall and click one. The decoder moves
onto it, and text starts to appear in the **Receive** pane. Leave **AFC**
and **SQL** on: AFC keeps the decoder on the signal, and SQL keeps noise
from printing as rubbish.

Faster: the **Signal browser** at the right shows what every PSK signal on
the waterfall is sending, all at once. Read down it and click a line that
interests you.

Listen for a while first. A contact looks like this:

```
CQ CQ CQ de K2ABC K2ABC K2ABC pse k
K2ABC K2ABC de W1XYZ W1XYZ kn
W1XYZ de K2ABC  Good morning, name is Ann, QTH Boston. Your RST 599. btu W1XYZ de K2ABC kn
```

| You read | It means |
|---|---|
| CQ | Calling any station. This one wants a contact. |
| de | "From". The call after it is the one sending. |
| k | Over, anyone may answer. |
| kn | Over, only the station named may answer. |
| btu | Back to you. |
| RST 599 | A signal report. 599 is a perfect signal. |
| sk | End of the contact. |
| 73 | Best wishes. |

## 3. Pick the station to call

Wait for a station calling **CQ**. Double-click its callsign in the received
text. The call goes into the **Call** box, and the box turns green if you
have never logged that station (amber if you already have it on this band
and mode).

**Look up** fills in the name and location from QRZ or HamQTH, once you
have set that up. See [Looking up a call](lookup.md).

## 4. Unlock transmit

Press **Unlock TX** at the bottom right. Transmit is locked every time
SimpleDigi starts, so that nothing keys your radio by surprise.

> **Escape**, or the **ABORT** button, stops a transmission at once. Use it
> without hesitation if anything looks wrong.

## 5. Answer

When the station has finished its CQ (the stripe stops), click the
**Answer** macro below the text box. It sends

```
K2ABC K2ABC de W1XYZ W1XYZ kn
```

with their call and yours filled in, and goes back to receive by itself.
The **ON AIR** lamp at the top right is lit while you transmit, and your own
text shows in the Receive pane in another colour.

If they come back to someone else, wait and try again after their contact,
or find another station. If nobody answers, nothing is wrong with you:
that is ordinary.

## 6. Have the contact

When they answer you, they send their name, location and your report. Fill
in what you learn: right-click a word and choose the field it belongs in. A
call or a locator can simply be double-clicked. Put the report they gave you in **Rcvd**.

Then it is your turn. Three macros, clicked one after another, make a
complete over:

1. **QSO** starts transmitting and sends `K2ABC de W1XYZ`.
2. **Me** adds your name, location and station.
3. **Over** adds `btu K2ABC de W1XYZ kn` and returns to receive when it has
   all been sent.

You need not wait between the clicks: each is added after the last.

To say something of your own, just type it in the text box after **QSO**
and before **Over**: while you transmit, each word goes out as you finish
it. To send a message typed on its own, press **Ctrl+Enter** (**⌘+Enter**
on a Mac): it is sent and the radio returns to receive.

> Keep overs short at first. PSK31 sends about 50 words a minute, and lower
> case is quicker to send than CAPITALS.

## 7. Finish and log

When the contact is ending, click **QSO**, then **73**. QSO starts
transmitting; 73 thanks them, signs off with `sk`, and returns to receive.

> **73** does not start the transmitter by itself. Clicked while you
> receive, it only puts its text in the text box: press **Ctrl+Enter**
> (**⌘+Enter** on a Mac) to send it.

Then click **Log contact**. The call, time, frequency, mode and reports go
into your log, and the fields are cleared for the next station. If no radio
frequency is known (a sound card without CAT rig control), type it first under
**More ▾**. The **Log…** button in the top bar shows your contacts. See [The log](log.md).

## Calling CQ yourself

1. Find a clear spot: a place on the waterfall with no stripe within about
   100 Hz either side. Click there holding **Shift**, so the decoder stays
   exactly where you clicked.
2. Watch it for half a minute to be sure it is free.
3. Click **CQ**. It sends the call and returns to receive.
4. Wait a little. An answer appears in the Receive pane. If none comes,
   click **CQ** again.

When someone answers, double-click their call and carry on from step 6.

## What to change, and what to leave

- The macros are yours to rewrite. Right-click one to edit its text. See
  [Macros](macros.md).
- **F1** to **F12** run the twelve macros of the bank shown, from the keyboard.
- Leave the settings alone until you have a reason. They are set for
  ordinary operating.

## If it does not go to plan

| What happens | Try this |
|---|---|
| Rubbish prints, or nothing | Line the signal up between the yellow lines; press **Zoom** to see it better. Check the mode: a wider stripe is not PSK31. See [Reading the waterfall](waterfall-basics.md). |
| Text prints, then stops mid-word | The signal faded. Lower the **SQL** slider a little to keep weak text printing. |
| "Transmit is locked" | Press **Unlock TX**. |
| A yellow line says the carrier is outside the radio's filter | Tune to a signal nearer the middle of the waterfall, or retune the radio so the station is nearer the middle. |
| Nobody answers, time after time | Check your power and [levels](levels.md), and that the radio is in USB. Then try a busier band or time of day. |
| You are told your signal is wide | Lower the transmit **Level**. See [levels](levels.md). |

More help: [Troubleshooting](troubleshooting.md).

## Where to go next

- [Tuning in a signal](tuning.md) and [Transmitting](transmit.md) describe
  every control you have just used.
- [Choosing a mode](choosing-a-mode.md) for when PSK31 is not the best
  tool: RTTY for contests, Olivia for weak and fading signals.
