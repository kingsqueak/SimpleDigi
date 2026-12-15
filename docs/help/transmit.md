# Transmitting

Everything that keys the radio is at the bottom of the main window: the
text box, the macro buttons, and the column of transmit buttons at the
right. This topic describes each of them, and the safeguards around them.

> **Escape**, or **ABORT**, stops a transmission at once, from anywhere in
> the window. It is never refused. Use it without hesitation.

## Transmit starts locked

Every time SimpleDigi starts, transmit is locked: nothing can key the
radio, not a macro, not **TX**, not **Tune**. Press **Unlock TX** when you
are ready to operate. The button then reads **Lock**; press it to lock
transmit again, for example when you leave the station.

Locking is also how two windows share one engine: only the window that
unlocked may transmit. In the others the button reads **Held elsewhere**.

## The buttons

| Button | What it does |
|---|---|
| **Unlock TX** / **Lock** | Allows this window to transmit, or forbids it again |
| **TX** | Starts transmitting (**Ctrl+T**). What is in the text box goes out, and you stay on the air for what you type next. |
| **RX** | Returns to receive (**Ctrl+R**) once the text box and what is queued have been sent. |
| **Tune** | Sends a steady carrier, for an antenna tuner or amplifier, and to set the transmit level. Press again to stop. It stops by itself after 30 seconds. |
| **ABORT (Esc)** | Unkeys now and throws away anything still queued |
| **Level** | How loud the audio sent to the radio is, from -30 to 0 dB. See [Setting receive and transmit levels](levels.md). |

**TX**, **RX**, **Tune** and **Level** work only while this window has
transmit unlocked.

## The text box

Type what you want to send. Its colours, font and size can be changed
with **Colours…** above the received text: see
[Text colours and fonts](text-look.md). Then:

The box works as in fldigi:

- **While you receive**, what you type waits in the box. You can prepare
  your answer while the other station is still sending.
- **Ctrl+T**, or **TX**, starts transmitting. What is in the box goes out
  and you stay on the air.
- **While you transmit**, each word goes out as you finish it with a space
  or Enter. The word you are typing stays in the box, so you can still
  correct it; if you stop typing for a second and a half it is sent as it
  is. With nothing to send, the transmitter idles.
- **Ctrl+R**, or **RX**, sends what is left and returns to receive.
- **Ctrl+Enter** (**⌘+Enter** on a Mac), pressed in the text box, does both for one short message:
  it sends the box and returns to receive by itself.

What you type stays in the box for the whole transmission: the part
already sent turns grey where it stands, the rest waits its turn. So with a
long text in a slow mode you can see how far it has got. Text that has gone
to the transmitter cannot be edited, but Backspace over it sends a
backspace, which takes the character back at the other station too (in the
modes that have one, PSK among them). The sent text leaves the box when you
return to receive. What you send also appears in the received text as it
goes out. Use the
**Control** key for Ctrl+T and Ctrl+R on a Mac too.

A macro works with the box in the same way. One with `<TX>` starts
transmitting: anything waiting in the box goes out first, then the macro's
text, and you can go on typing. One with `<RX>` sends what is left in the
box, then its own text, and returns to receive. A macro with neither puts
its text into the box, so you can check it and add to it first. See
[Macros](macros.md).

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
| starting | The radio is being keyed. With wideband IQ, its dial is moved first. |
| TRANSMITTING | On the air, with the frequency when it is known |
| TUNE CARRIER | The **Tune** carrier is on |
| finishing | The modem is sending its ending, and the radio is about to unkey |
| … bytes queued | Text still waiting to be sent |
| picture … waiting | A picture waiting to go out |
| last start refused | The engine would not key, and why: the radio's filter, or a frequency the radio did not take |

## Sending a picture

Press **Send a picture…** on the **Picture** tab, or under **Macros ▾**. It
works in some MFSK and Thor modes, IFKP, FSQ and WEFAX: see
[Sending a picture](messages-pictures.md#sending-a-picture).

## Safeguards

SimpleDigi protects the radio in several ways, none of which you need to
set:

- **A time limit.** A transmission that runs longer than 5 minutes is
  stopped, in case something got stuck. Raise **Longest transmission** on
  the **Engine** page of [Settings](settings.md) for long picture or fax
  sends; the **Send a picture** window offers to do it for you.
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
  **ABORT**, **RX**, **TX**, **Lock** or another macro.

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
only. **Morse ID speed** sets how fast the Morse goes: 18 WPM to begin with,
easy to copy by ear.

**Write a text in the waterfall** draws words of your own, typed in
**Waterfall text**, in the same way as the mode's name. These set how such text looks:

| Setting | Usual | When to change it |
|---|---|---|
| **Small font for waterfall text** | On | Off for larger letters, with lower case. They take about twice as long to send. |
| **Characters per line in waterfall text** | 1 | More letters side by side: quicker to send, but wider |
| **Keep waterfall text within 500 Hz** | On | Leave it on, so the text does not spread over other stations |
| **Keep waterfall text within the mode's width** | On | Off if you want several letters on a line in a narrow mode such as BPSK31. Check that the frequencies beside you are free. |

## Starting and ending cleanly

Also on the **All modes** page:

| Setting | Usual | When to change it |
|---|---|---|
| **Steady tone before transmitting** | 0 s | Sends a plain tone before your signal. Try 0.5 to 1 second if your amplifier or VOX is slow and stations miss your first letters. |
| **Fade-in and fade-out time** | 100 ms | How gently your signal starts and stops, in the modes where the fade is turned on (such as **Fade in the start of a PSK transmission**). Raise it to 200 if you are told of clicks. |
| **Transmit offset** | 0 Hz | Only for a radio that transmits off the frequency it receives on: 10 sends 10 Hz lower, -10 sends 10 Hz higher. Not used with wideband IQ. To stay put while AFC follows a station, use **HOLD TX** instead. |

## Where your signal goes

You transmit where you receive: on the carrier, the yellow triangle on the
waterfall. To call someone, tune to them; to call CQ, **Shift**+click a
clear spot first.

The exception is **HOLD TX**, beside **AFC**. While it is on you transmit at
the red line marked TX, wherever the decoder goes. Use it when you call CQ,
so that you stay put while AFC follows a station that answers a little off
frequency, and turn it off before you answer someone else. See
[Tuning in a signal](tuning.md#hold-tx-stay-on-your-own-frequency).

With [wideband IQ](iq-input.md) the radio's dial moves before a
transmission so the signal goes out on the decoder's frequency; the line
says where.

While you transmit, the waterfall shows your own signal where it goes out,
so a glance tells you that you are on the air and where. It is the signal
SimpleDigi sends to the radio, not what the antenna radiates: it shows
even when the radio makes no power. Two settings on the **All modes** page
of [Settings](settings.md) control it: **Show my
signal on the waterfall while transmitting** turns it off, and
**Brightness of my signal on the waterfall** makes it brighter or dimmer.
Neither changes what is sent.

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
| "Not sent: the transmission is ending" | The text came as the last transmission was finishing. It stays in the box, ready: press **TX** again once it has ended. |
| Text went back to normal (not greyed) in the box | The transmission did not start (refused, or stopped before it began), so nothing was sent. Press **TX** to send it again. |
| **Held elsewhere** | Another SimpleDigi window on the same engine has unlocked transmit; lock it there |
| The radio does not key with a sound card | Check **PTT** under the audio source button. See [Using a sound card](sound-card.md). |
| "The carrier … is outside the radio's filter" | Move the decoder towards the middle of the waterfall |
| The transmission stops by itself after a few minutes | The time limit. Raise **Longest transmission** in [Settings](settings.md). |
| Others say your signal is wide or has bars beside it | Lower **Level**. See [levels](levels.md). |
| Your own text does not show in red | It shows as it goes out; nothing is wrong if the radio keyed |

More help: [Troubleshooting](troubleshooting.md).
