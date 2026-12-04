# Connecting your radio over TCI

TCI is a network connection to the program that runs your radio, such as
SimpleHPSDR or ExpertSDR3. It carries everything SimpleDigi needs: the
received audio, the transmit audio, the frequency and the transmit switch.
There are no audio cables and no sound devices to choose.

If your radio has no such program, see [Using a sound card](sound-card.md).

## Before you start

1. Start your radio program and switch the radio on in it.
2. Turn its **TCI server** on. It is in that program's settings; note the
   port it shows. 50001 is the usual one.
3. Put the radio in **USB**, or in its digital mode on the upper sideband
   (often called DIGU). Digital modes use the upper sideband on every band.

## Connecting

1. In SimpleDigi, click the button that reads **No audio**, at the top of the
   main window.
2. Under **TCI server (the radio)**, check the address and the port. The
   address `127.0.0.1` is right when the radio program runs on this
   computer; if it runs on another computer, type that computer's address.
   The port must be the one the radio program shows.
3. Leave **Receiver** at 0 for the radio's first (main) receiver. 1 is the
   second receiver.
4. Leave **Wideband IQ** off for now. It is described in
   [Wideband IQ input](iq-input.md).
5. Click **Connect**.

## What you should see

- The button now reads **TCI**, the address, and **running**.
- The waterfall starts to move.
- Next to it, the radio's frequency in MHz, its mode and its name appear.
- The level meter beside **Gain** shows a green bar.

SimpleDigi remembers the connection. The next time it starts, it connects by
itself, and if the radio program is not running yet it keeps trying every few
seconds until it is.

## Tuning the radio from SimpleDigi

Type a frequency in MHz in the frequency box, such as `14.070`, and press
Enter. The radio follows. Turning the radio's own dial works as well, and
SimpleDigi shows the new frequency.

## The radio's filter

To show you a wide waterfall, SimpleDigi asks the radio for a wide receive
filter when it connects, and sets the transmit filter to match, so that you
can transmit wherever you can see a signal.

If the radio keeps a narrower filter, a yellow line under the top bar tells
you so. You can still operate: the waterfall then shows only what the filter
passes, and you can only transmit inside it. To get rid of the line, widen
the filter on the radio.

> If you would rather SimpleDigi left the radio's filters alone, set
> **Radio filter width to request** to 0 in **Settings**.

## If it does not work

| What you see | What to do |
|---|---|
| The button reads **connecting** or **error**, and never **running** | The radio program is not running, its TCI server is off, or the address or port is wrong. |
| It is **running** but the waterfall is black | The radio is off in the radio program, or the wrong receiver is chosen. |
| "The radio did not move to …" | The radio's tuning is locked. Unlock it on the radio and tune again. |
| The frequency box is grey and reads **no radio** | The radio program has not said what radio it is yet. Wait a few seconds, or connect again. |

The **Events** button lists what happened, with the time, when you need to
see why a connection dropped.

Next: [Setting receive and transmit levels](levels.md).
