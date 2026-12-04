# SCAMP

SCAMP is a recent mode made for very simple radios: home-built, low
power, the kind that can send only one tone at a time or only switch a
carrier on and off. It is narrow and slow, and it **corrects errors**,
which the other simple modes (RTTY, CW) do not.

Few stations use it yet. Arrange a contact, or look where builders of
small radios gather.

## Which one

| Mode | Speed | Width | What it is |
|---|---|---|---|
| **SCAMPFSK** | About 20 words a minute | 135 Hz | Two tones 67 Hz apart. The usual choice. |
| **SCFSKSLW** | About 9 | 70 Hz | The same, slower and narrower, for weaker signals |
| **SCFSKVSL** | About 5 | 35 Hz | Slower again. Needs steady radios: the tones are 21 Hz apart. |
| **SCOOKSLW** | About 9 | 28 Hz | One tone switched on and off, like slow Morse. For transmitters that can only be keyed. |

Both stations must use the same one.

## How it sends

Text goes out in **frames** of two characters, each protected so that a
few damaged bits are put right. So text appears on the other screen **two
characters at a time**: one frame takes about a second in SCAMPFSK, two
in the slow modes, four in the very slow one.

| You see | It means |
|---|---|
| `#` | A frame was too damaged to repair. Two characters are missing there. |
| `\` and a new line | The other station has ended its transmission |

## Capitals only

SCAMP sends capital letters, figures and the common signs. What you type
in lower case goes out in capitals. Other characters, accented letters
among them, can be sent but take a whole frame each, so they are slow.

## Tuning

- **Click the middle of the signal**, so its two tones sit between the
  yellow lines. In **SCOOKSLW** there is one tone: click on it.
- **◀** and **▶** jump to the next SCAMP signal below or above. See
  [Tuning in a signal](tuning.md).
- Tune closely: the signal is narrow. Use **Zoom**.
- **AFC, SQL and REV do nothing in SCAMP.** It works out for itself which
  way up the two tones are, so the sideband does not matter.
- The signal's strength shows beside the AFC and SQL switches as `s/n`.

If you tune in part-way through a transmission, it can take a while
before the decoder finds its place and text appears. A station's resync
signals (see the settings) make that quicker.

## Sending

- Keep it short. At 20 words a minute or less, a long macro takes
  minutes.
- When you stop typing, the transmitter stays on and sends empty frames.
  Press **RX**, or end a macro with `<RX>`.
- The two-tone modes are **continuous full power**: run the radio at half
  its rating or less. See
  [Setting receive and transmit levels](levels.md).

## Settings

On the **SCAMP** page of [Settings](settings.md). Both change only what
you send.

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Send each SCAMP frame (times)** | 1 | 2 or 3 sends everything twice or three times over. Use it when the other station sees many `#`: it gets through, at half or a third of the speed. |
| **SCAMP resync every (frames)** | 0 (never) | Sends the start signal again after this many frames, so a station that tuned in late, or lost you in a fade, picks you up again. Try 5 for long transmissions. |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints from a signal that looks right | Give it a few frames, or wait for the station's next transmission. Then check the mode: the four do not read each other. |
| Many `#` | The signal is weak or fading. Ask the station to send each frame twice, or agree a slower mode. |
| Text stops in mid-transmission and does not come back | The decoder lost its place in a fade. Ask the station to set a resync. |
| ◀ and ▶ find nothing | No SCAMP signal that way, or it is too weak to pick out |

More help: [Troubleshooting](troubleshooting.md).
