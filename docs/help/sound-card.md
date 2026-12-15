# Using a sound card

For a radio without TCI. The radio's receive audio comes into the computer
through a sound device, and your transmit audio goes back out through one.
The device may be inside the radio (most radios with a USB socket show up as
**USB Audio CODEC**) or an interface box between the radio and the computer.

## Before you start

1. Connect the radio to the computer and switch it on.
2. Put the radio in **USB**, or in its data mode on the upper sideband
   (USB-D, DATA-U, DIGU: the name depends on the make). Digital modes use
   the upper sideband on every band.
3. Turn off the radio's speech compressor and any transmit equaliser. They
   distort digital signals.

## Setting it up

Click the button that reads **No audio** at the top of the main window, and
look under **Sound card (a radio without TCI)**.

| Setting | What to choose |
|---|---|
| **Input** | The device the radio's receive audio comes in on. |
| **Output** | The device that carries your transmit audio to the radio. Not your speakers. |
| **PTT** | How SimpleDigi switches the radio to transmit. See below. |
| **Radio's dial through rigctld** | On if you run hamlib's rigctld. See below. |

Then click **Open the sound card**. The button at the top now reads **Sound
card · running**, and the waterfall starts to move.

> The waterfall shows only what the radio's own filter passes, about 3 kHz.
> Use a wide filter on the radio: 2.4 kHz or more.

## PTT: switching to transmit

| Choice | When to use it |
|---|---|
| **VOX** | The radio keys itself when it hears audio. Nothing else to connect: turn on VOX (or "data VOX") on the radio. The simplest choice. |
| **rigctld** | You run hamlib's rigctld for the radio. SimpleDigi tells it to key, at `127.0.0.1:4532`. If yours listens elsewhere, tick **Radio's dial through rigctld** and type its address. |
| **Serial port RTS** or **DTR** | Your interface keys the radio from a line of a serial port. Type the port in **Port**, such as `/dev/cu.usbserial-1420` on a Mac, `/dev/ttyUSB0` on Linux or `COM3` on Windows. If one line does not key the radio, try the other. |

With VOX the very start of a transmission can be cut off while the radio
switches over. With the other choices SimpleDigi waits a moment after keying
before it sends audio (**Delay before audio** in **Settings**, 50 ms to
begin with). Raise it if the other station misses your first letters.

## The radio's frequency

A sound card carries only audio, so SimpleDigi does not know what frequency
the radio is on. The frequency box reads **no radio**, and you tune the
radio by its own dial. You can still operate; when you log a contact, type
the frequency under **More ▾**.

To have SimpleDigi read and set the frequency, run hamlib's **rigctld** for
your radio, turn on **Radio's dial through rigctld** and give its address
(`127.0.0.1:4532` unless you started it otherwise). The log, the DX cluster
and the waterfall's scale then use the real frequency.

## Where to transmit on the waterfall

Your radio's transmit filter passes about 300 to 2700 Hz. Outside that,
your signal comes out weak or not at all. Stay between about 500 and
2500 Hz. SimpleDigi warns you with a yellow line when the place you have
tuned to is likely to be outside the filter.

## If it does not work

| What you see | What to do |
|---|---|
| The waterfall is black | Wrong **Input**, or the radio's audio output level is at zero. Check the level meter beside **Gain**: no bar means no audio is arriving. |
| The radio does not transmit | Wrong **Output** or **PTT** choice, VOX off on the radio, or transmit is still locked: press **Unlock TX**. |
| The radio transmits but shows no power | The transmit level is too low, the radio is not taking its audio from the USB or rear socket (a menu setting on the radio), or you are outside its transmit filter. |
| You hear your signal from the computer's speakers | **Output** is the speakers and not the radio. |

Next: [Setting receive and transmit levels](levels.md). With a sound card
this matters even more: a radio's USB input is very sensitive.
