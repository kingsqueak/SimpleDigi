# Troubleshooting

Start at the top and work down: each part depends on the one before it. A
signal cannot decode if no audio arrives, and nobody can answer a signal
that never left the radio.

Every mode and every window also has its own table of what to try, at the
end of its topic. The links here lead to them.

## First, look at these

Four things in the main window tell you most of what is wrong, before you
change anything.

| Look at | It should be | If it is not |
|---|---|---|
| The dot at the top left | Green | [SimpleDigi itself](#simpledigi-itself) |
| The audio button beside it | **running**, with the name of your radio or sound card | [Nothing on the waterfall](#nothing-on-the-waterfall) |
| The meter beside **Gain** | Green, around the middle | [Setting receive and transmit levels](levels.md) |
| Under the top bar | No yellow or red line | [The yellow lines](main-window.md#the-yellow-lines) say what each one means |

Then press **Events**, at the top right. It lists what happened, with the
time, and the problems in red. Very often the reason is already written
there. See [The Events window](events.md).

## Nothing on the waterfall

A black waterfall means no audio is arriving.

| Check | How |
|---|---|
| Is a source open? | The audio button must read **running**. Click it and connect to the radio, or open the sound card. |
| TCI: the button reads **connecting** or **error** | The radio program is not running, its TCI server is off, or the address or port is wrong. See [Connecting your radio over TCI](connect-radio.md#if-it-does-not-work). |
| TCI: **running**, but black | The radio is off in the radio program, or **Receiver** names a receiver that is not in use |
| Sound card: black | Wrong **Input**, the radio's audio output is at zero, or macOS blocked Microphone access. See [Using a sound card](sound-card.md#if-it-does-not-work). |
| Wideband IQ: black | The radio program is not sending IQ over TCI. Look for that setting in it. See [Wideband IQ input](iq-input.md). |
| The meter beside **Gain** shows a bar, but the waterfall is dark | Audio is arriving and the picture is too dim. Move **Contrast**, under the waterfall. Do not raise the gain for this. |
| Signals in only part of the width | The radio's filter is narrower than the view. Widen the filter on the radio. |

## Signals show, but nothing prints

| Check | How |
|---|---|
| Is it the right mode? | Each mode has its own look and sound. See [Reading the waterfall](waterfall-basics.md#what-the-common-modes-look-like), or turn on **SigID** and let SimpleDigi name it: [Signals heard](signals-heard.md). |
| Is the decoder on the signal? | The signal must sit between the two yellow lines. Press **Zoom**, then click its middle. See [Tuning in a signal](tuning.md). |
| Is the squelch shut? | Look at the meter beside the **SQL** slider. Grey on a good signal: move the slider left, or turn **SQL** off for a moment. |
| Is the signal strong enough? | A signal you can barely see will not print in a fast mode. Try another station first, to know your set-up works. |
| Is the level right? | A red meter beside **Gain** spoils decoding. See [levels](levels.md). |
| Is the radio on the right sideband? | Digital modes are sent on USB, on every band. A radio left on LSB turns most signals upside down. |

## Text prints, but it is rubbish

| What you see | Try this |
|---|---|
| Random letters when nobody is sending | Turn **SQL** on |
| Rubbish from a signal that looks good | Wrong mode, or the decoder is beside the signal. Tune again with **Zoom**. |
| RTTY that makes no sense though it is tuned | Press **REV**. See [RTTY](mode-rtty.md#upside-down-rev). |
| RTTY that prints figures where words should be | See [Letters and figures](mode-rtty.md#letters-and-figures) |
| Good text, then rubbish, then good | The signal is fading, or another station is on top of it. A slower or sturdier mode gets through better: [Choosing a mode](choosing-a-mode.md). |
| Text stops in mid-word | The squelch closed. Lower the **SQL** slider a little. |
| The decoder wanders off the signal | Turn **AFC** off, tune again, and turn it back on. If it jumps to other signals by itself, **Follow** is on: [Signals heard](signals-heard.md#follow). |

More in [Received text](receive.md#if-the-text-is-not-right) and in the
topic for the mode.

## You cannot transmit

| What you see | Try this |
|---|---|
| "Transmit is locked" | Press **Unlock TX**. Transmit is locked every time SimpleDigi starts. |
| "Another window holds transmit" | Another SimpleDigi window has transmit unlocked. Press **Lock** there, or close it. |
| "… sends pictures only" | You pressed **TX** in WEFAX, which sends nothing but pictures. Use **[Send a picture…](messages-pictures.md#sending-a-picture)** on the **Picture** tab. |
| "The picture waiting … cannot be sent in …" | You changed the mode after choosing a picture to send. Press **ABORT** to drop the picture, or go back to its mode. |
| **Unlock TX** cannot be pressed | The window is not connected to the engine (a red dot), or a yellow line says it is monitor-only. See [SimpleDigi itself](#simpledigi-itself). |
| "Transmit refused" | The reason follows it in the status line. With a recording as the audio source, there is no radio to transmit on. |
| A yellow line: the carrier is outside the radio's filter | Move the decoder towards the middle of the waterfall |
| **ON AIR** lights, but the radio does not key (sound card) | Check **PTT** in **Settings → Rig Control**, and VOX on the radio if you chose VOX. See [Using a sound card](sound-card.md#ptt-switching-to-transmit). |
| The radio keys, but shows no power | The transmit **Level** is too low, or the radio is not taking its audio from the USB or rear socket (a menu setting on the radio) |
| It stops by itself after some minutes | The time limit, 5 minutes unless you changed it. See [Safeguards](transmit.md#safeguards). |
| A macro button does nothing | Transmit is locked, or the button is marked ⚠. See [Macros](macros.md#when-a-macro-does-not-work). |

More in [Transmitting](transmit.md#when-transmitting-does-not-work).

## You transmit, but nobody answers

| Check | How |
|---|---|
| Is power going out? | Look at the radio's power meter while you send. In PSK, about half the tune power is normal. |
| Is the signal clean? | The radio's ALC meter should barely move. An overdriven signal is wide and decodes worse. See [levels](levels.md#transmit-level). |
| Is the radio on USB? | On LSB your signal is upside down to everyone else |
| Are you where the other station listens? | Your signal goes out where the yellow lines are: tune onto the station you are calling before you answer. If a red **TX** line stands somewhere else on the waterfall, **HOLD TX** is on and you transmit there: turn it off before you answer a station. See [HOLD TX](tuning.md#hold-tx-stay-on-your-own-frequency). |
| Are you in the same mode? | Close is not enough: a station in BPSK63 cannot read BPSK31. Sending **RSID** lets the other station's program switch by itself: [Identifying your station](transmit.md#identifying-your-station). |
| Is anyone there? | Try a busier band or time of day, or look yourself up on PSK Reporter to see who hears you: [Online logs and PSK Reporter](online.md#psk-reporter) |

## The frequency is wrong, or will not change

| What you see | Try this |
|---|---|
| The frequency box is grey and reads **no radio** | The radio program has not said what radio it is yet. Wait a few seconds, or connect again. With a sound card, CAT is set up in **Settings → Rig Control** (Hamlib, rigctld or flrig): [The radio's frequency](sound-card.md#the-radio-s-frequency). |
| "The radio did not move to …" | The radio's tuning is locked. Unlock it on the radio and tune again. |
| The decoder will not go past a certain audio frequency | The lowest and highest are set on the **All modes** page of [Settings](settings.md) |
| The log shows the wrong frequency | SimpleDigi logs what the radio reports. With no radio connected, type it under **More ▾** before you log. |
| Wideband IQ: a known station shows on the wrong side of the dial | Turn **I/Q swap** on. See [I/Q swap](iq-input.md#i-q-swap). |

## The log and the online services

Each has its own table:

| For | See |
|---|---|
| A contact that was not logged, a log file that cannot be read | [The log](log.md#when-something-is-not-right) |
| A lookup that finds nothing | [Looking up a call](lookup.md#when-it-does-not-work) |
| QRZ, eQSL, another logger, PSK Reporter | [Online logs and PSK Reporter](online.md#when-something-is-not-right) |
| Serial numbers, dupes, the Cabrillo file | [Contests](contest.md#when-something-is-not-right) |
| The DX cluster | [The DX cluster](cluster.md#when-something-is-not-right) |
| Alerts that do not sound, or sound too often | [Alerts](alerts.md#when-something-is-not-right) |
| flmsg, flamp and flarq | [NBEMS](nbems.md#when-something-is-not-right) |

## SimpleDigi itself

| What you see | Try this |
|---|---|
| The dot at the top left is red | The window has lost the engine, the part that decodes and talks to the radio. Close SimpleDigi and start it again. If it comes back red, look in **Events**. |
| A yellow line: "Monitor only" | This window can watch but not change anything. Close it and start SimpleDigi again. |
| A red bar: **RADIO STATE UNKNOWN** | The connection to the radio was lost while it was transmitting. Look at the radio now, and unkey it by hand if it is still sending. |
| A setting cannot be changed | See [When you cannot change a setting](settings.md#when-you-cannot-change-a-setting) |
| A setting did something you did not expect | Open **Settings**: pages with changed settings carry a count, and each changed setting has a **Default** button to put it back |
| You want to start again from nothing | Close SimpleDigi and rename its settings folder: [Where the settings are kept](settings.md#where-the-settings-are-kept). It starts with the defaults. Your macros, your station details and your log (`logbook.adi`) are in that folder too, so copy the log back, or rename the folder back to return to what you had. |

## Asking for help

When you cannot find the cause, send these with your question:

1. In **Events**, press **Save…** to save the whole list.
2. If the **Engine log file** button is there, open the file and save a copy.
3. Say what you were doing, what you expected, what happened, and at what time.
4. For a signal that would not decode, add a [recording](recording.md) of it.

See [Reporting a problem](events.md#reporting-a-problem).

Words you do not know are in [Words used in this help](glossary.md).
