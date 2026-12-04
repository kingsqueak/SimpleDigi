# Transmitting

Everything that keys the radio is at the bottom of the main window: the
text box, the macro buttons, and the column of transmit buttons at the
right. This topic describes each of them, and the safeguards around them.

> **Escape**, or **ABORT**, stops a transmission at once, from anywhere in
> the window. It is never refused. Use it without hesitation.

## Transmit starts locked

Every time SimpleDigi starts, transmit is locked: nothing can key the
radio, not a macro, not **Send**, not **Tune**. Press **Unlock TX** when you
are ready to operate. The button then reads **Lock**; press it to lock
transmit again, for example when you leave the station.

Locking is also how two windows share one engine: only the window that
unlocked may transmit. In the others the button reads **Held elsewhere**.

## The buttons

| Button | What it does |
|---|---|
| **Unlock TX** / **Lock** | Allows this window to transmit, or forbids it again |
| **Send** | Sends what is in the text box, then returns to receive when it has all gone out. Pressed while already transmitting, it adds the text to what is being sent. |
| **RX** | Returns to receive once what is queued has been sent. Use it to end an over you started with a macro that has no `<RX>`. |
| **Tune** | Sends a steady carrier, for an antenna tuner or amplifier, and to set the transmit level. Press again to stop. It stops by itself after 30 seconds. |
| **ABORT (Esc)** | Unkeys now and throws away anything still queued |
| **Level** | How loud the audio sent to the radio is, from -30 to 0 dB. See [Setting receive and transmit levels](levels.md). |

**Send**, **RX**, **Tune** and **Level** work only while this window has
transmit unlocked.

## The text box

Type what you want to send. Then:

- **Ctrl+Enter** (**⌘+Enter** on a Mac), or **Send**, sends it. The box is
  emptied, and the radio returns to receive when the text has gone out.
- While a transmission is going on, text you send is added to the end of
  it, so you can type the next sentence while the first is still going out.

A macro without `<TX>` puts its text into the box instead of sending it, so
you can check it and add to it first. See [Macros](macros.md).

> Keep overs short. Most keyboard modes are slower than typing: BPSK31
> sends about 50 words a minute. Lower case is quicker to send than
> CAPITALS in PSK.

## The ON AIR lamp and the transmit line

**ON AIR**, at the top right, is lit while you transmit, and also whenever
SimpleDigi is not sure the radio is unkeyed. Under the macro buttons a line
says what transmit is doing:

| The line says | Meaning |
|---|---|
| Locked | Transmit is locked. After a transmission it also says how the last one ended. |
| receiving · this window holds transmit | Unlocked and ready |
| TRANSMITTING | On the air, with the frequency when it is known |
| TUNE CARRIER | The **Tune** carrier is on |
| finishing | The modem is sending its ending, and the radio is about to unkey |
| … bytes queued | Text still waiting to be sent |
| last start refused | The engine would not key, and why: the radio's filter, or a frequency the radio did not take |

## Safeguards

SimpleDigi protects the radio in several ways, none of which you need to
set:

- **A time limit.** A transmission that runs longer than 5 minutes is
  stopped, in case something got stuck. Raise **Longest transmission** on
  the **Engine** page of [Settings](settings.md) for long picture or fax
  sends.
- **The tune limit.** The tune carrier stops after 30 seconds (**Longest
  tune carrier**, at most 2 minutes).
- **The radio's filter.** When the radio reports its filters, as a TCI
  radio does, SimpleDigi will not key where your signal would fall outside
  them; a yellow line says so before you try. With a sound card it only
  warns, when the carrier is outside about 300 to 2700 Hz.
- **A lost radio.** If the connection to the radio is lost while it is
  keyed, a red bar says **RADIO STATE UNKNOWN**. Look at the radio and
  unkey it by hand if needed.
- **No surprises from macros.** A macro that transmits does nothing while
  transmit is locked, and a repeating macro stops as soon as you press
  **ABORT**, **RX**, **Send**, **Lock** or another macro.

## Identifying your station

Three settings on the **All modes** page of [Settings](settings.md) send an
identification with every transmission, if your licence asks for one or you
want to be easier to find:

| Setting | What it sends |
|---|---|
| **Send my call in Morse after each transmission** | DE and your call in Morse at the end. Needs **Your callsign**. |
| **Write the mode name in the waterfall** | The mode's name in letters on other stations' waterfalls, before your signal |
| **Send RSID at the start of each transmission** | A short burst that tells other programs your mode. See [Signals heard](signals-heard.md). |

The macro tags `<CWID>` and `<ID>` do the first two for one transmission
only.

## Where your signal goes

You transmit where you receive: on the carrier, the yellow triangle on the
waterfall. To call someone, tune to them; to call CQ, **Shift**+click a
clear spot first.

With [wideband IQ](iq-input.md) the radio's dial moves before a
transmission so the signal goes out on the decoder's frequency; the line
says where.

## Sending to a file instead

**Macros ▾**, then **Send the text box to a WAV file…**, makes the sound of
the text box in the mode and at the carrier in use, into a WAV file.
Nothing is transmitted. See [Recording and playing audio](recording.md).

## When transmitting does not work

| What happens | Try this |
|---|---|
| "Transmit is locked: press Unlock TX first" | Press **Unlock TX** |
| **Unlock TX** cannot be pressed | This window is monitor-only (a yellow line says so), or it is not connected to the engine |
| "Transmit refused" in the status line | The reason follows it. With a recording as the audio source, for one, there is no radio to transmit on. |
| **Held elsewhere** | Another SimpleDigi window on the same engine has unlocked transmit; lock it there |
| The radio does not key with a sound card | Check **PTT** under the audio source button. See [Using a sound card](sound-card.md). |
| "The carrier … is outside the radio's filter" | Move the decoder towards the middle of the waterfall |
| The transmission stops by itself after a few minutes | The time limit. Raise **Longest transmission** in [Settings](settings.md). |
| Others say your signal is wide or has bars beside it | Lower **Level**. See [levels](levels.md). |
| Your own text does not show in red | It shows as it goes out; nothing is wrong if the radio keyed |

More help: [Troubleshooting](troubleshooting.md).
