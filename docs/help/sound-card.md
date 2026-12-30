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
4. On **macOS**, opening a sound card asks for **Microphone** permission so
   SimpleDigi can receive audio from the radio. If you denied it, allow
   SimpleDigi in **System Settings → Privacy & Security → Microphone** and
   open the sound card again.

## Setting it up

Click the button that reads **No audio** at the top of the main window, and
look under **Sound card (a radio without TCI)**.

| Setting | What to choose |
|---|---|
| **Input** | The device the radio's receive audio comes in on. |
| **Output** | The device that carries your transmit audio to the radio. Not your speakers. |
| **Rig Control…** | Opens **Settings → Rig Control** to set up CAT radio control and PTT. See below. |

Then click **Open the sound card**. The button at the top now reads **Sound
card · running**, and the waterfall starts to move.

> The waterfall shows only what the radio's own filter passes, about 3 kHz.
> Use a wide filter on the radio: 2.4 kHz or more.

## PTT: switching to transmit

Choose how SimpleDigi switches the radio to transmit in **Settings → Rig
Control** (under **PTT**):

| Choice | When to use it |
|---|---|
| **VOX** | The radio keys itself when it hears audio. Nothing else to connect: turn on VOX (or "data VOX") on the radio. The simplest choice. |
| **CAT (through rig control)** | Keys through the CAT backend configured on the same page (**Hamlib**, **rigctld**, or **flrig**). If Kind is **None**, CAT PTT falls back to an external `rigctld` at `127.0.0.1:4532` (or whatever address you set). |
| **Serial port RTS** or **DTR** | Your interface keys the radio from a line of a serial port. Pick the port from the list (press **Refresh** after plugging in a USB adapter), such as `/dev/cu.usbserial-1420` on a Mac, `/dev/ttyUSB0` on Linux or `COM3` on Windows. If one line does not key the radio, try the other. |

With VOX the very start of a transmission can be cut off while the radio
switches over. With the other choices SimpleDigi waits a moment after keying
before it sends audio (**Delay before audio**, 50 ms to begin with). Raise
it if the other station misses your first letters.

## The radio's frequency

A sound card carries only audio, so without CAT control SimpleDigi does not
know what frequency the radio is on. The frequency box reads **no radio**,
and you tune the radio by its own dial. You can still operate; when you log
a contact, type the frequency under **More ▾**.

To have SimpleDigi read and set the frequency, open **Settings → Rig
Control** and choose a **Kind**:

| Kind | When to use it |
|---|---|
| **None** | No CAT control; tune the radio by hand. |
| **Hamlib (rigctld started here)** | SimpleDigi starts and stops `rigctld` for you while the sound card is open. Search for your **Rig model**, pick the **Serial port** and **Speed** matching the radio's CAT menu, and optionally add extra `-C` options (such as `civaddr=0x94`) or a custom `rigctld` path. DTR is always held low on serial ports opened for `rigctld` (and `dtr`, `rts`, `ptt` and `dcd` options are refused) so the radio is never keyed by accident. |
| **rigctld already running** | Connects to a `rigctld` you run yourself (`127.0.0.1:4532` by default). |
| **flrig (XML-RPC)** | Connects to flrig's XML-RPC server (`127.0.0.1:12345` by default). flrig keeps the serial port, and CAT keying uses flrig's PTT setting. |

The **Live status** card on that page shows whether the radio is connected
and what frequency and mode it reports, with a **Reconnect** button (active
while receiving). Once connected, the log, the DX cluster and the waterfall's
scale use the real frequency.

## Where to transmit on the waterfall

Your radio's transmit filter passes about 300 to 2700 Hz. Outside that,
your signal comes out weak or not at all. Stay between about 500 and
2500 Hz. SimpleDigi warns you with a yellow line when the place you have
tuned to is likely to be outside the filter.

With CAT connected, a **QSY** button appears to the left of **AFC**: click
it to shift the radio's dial and move the tuned signal to your **Sweet spot**
(`1500 Hz` by default, in **Settings → All modes**), and right-click it to
return. See [Tuning in a signal](tuning.md#qsy-move-a-signal-to-the-sweet-spot-sound-card).

## If it does not work

| What you see | What to do |
|---|---|
| The waterfall is black | Wrong **Input**, the radio's audio output level is at zero, or (on macOS) Microphone permission was blocked. Check the level meter beside **Gain**: no bar means no audio is arriving. |
| The radio does not transmit | Wrong **Output** or **PTT** choice in **Settings → Rig Control**, VOX off on the radio, or transmit is still locked: press **Unlock TX**. |
| The radio transmits but shows no power | The transmit level is too low, the radio is not taking its audio from the USB or rear socket (a menu setting on the radio), or you are outside its transmit filter. |
| CAT does not connect | Check the status message and settings in **Settings → Rig Control**, make sure no other program holds the serial port, and press **Reconnect**. |
| You hear your signal from the computer's speakers | **Output** is the speakers and not the radio. |

Next: [Setting receive and transmit levels](levels.md). With a sound card
this matters even more: a radio's USB input is very sensitive.
