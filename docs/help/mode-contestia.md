# Contestia

Contestia is Olivia made faster. It looks and sounds the same and is used
the same way, but it sends **twice as fast** as the Olivia mode with the
same numbers. The price: it sends **capital letters only**, and it reads
slightly less far into the noise.

Pick it when Olivia would get through but is too slow for comfort: a
contest-style exchange or a chat on a weak, fading band.

Everything in the [Olivia](mode-olivia.md) topic about tuning, receiving
and sending holds for Contestia. This topic covers what differs.

## Reading the name

As Olivia: **tones / width**. **Cont-8/250** uses 8 tones in 250 Hz. More
tones is slower and reads weaker signals; more width is faster.

Contestia and Olivia do not read each other, even with the same numbers.

## Which one

| Mode | Speed | Text appears every | Use it for |
|---|---|---|---|
| **Cont-4/250** | About 40 words a minute | Half a second | The usual choice: quick, narrow, robust |
| **Cont-8/250** | About 30 | 1 second | Weaker signals, same room |
| **Cont-4/125** | About 20 | 1 second | The narrowest that is still pleasant to use |
| **Cont-8/500**, **Cont-4/500** | About 60 and 80 | Half a second or less | Fast chat when there is room |
| **Cont-16/500** | About 40 | 1 second | Weak signals at a good speed |
| The **1K** and **2K** modes | Faster again | | VHF and FM, or where the width is allowed |
| **Cont-64/500**, **64/1K**, **64/2K** | About 15, 30 and 60 | 4, 2 and 1 seconds | Extreme weak-signal work |

Speeds are rough.

## Capitals only

Contestia has capitals, figures and the common signs. What you type in
lower case is sent in capitals. A sign it does not have goes out as `?`,
and an accented letter as a full stop.

If you would sooner read lower case, turn on **Show received text in lower
case**, on the **All modes** page of [Settings](settings.md). It changes
only what you see.

## Tuning and receiving

- **Click the middle of the signal.** The decoder searches either side of
  your tuning and locks on by itself. **AFC does nothing**, and is not
  needed.
- Text comes in blocks of a few letters, after a short wait at the start.
- `s/n` and `f/o` show beside the AFC and SQL switches while text prints:
  the signal's strength, and how far the station is from your tuning
  mark.
- If a good signal prints nothing, press **REV**.
- Leave **SQL** on to keep noise letters down.
- **Send an RSID**, and use the other station's: the many Olivia and
  Contestia modes cannot be told apart by eye.

## Settings

On the **Contestia** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Tuning search range** | 8 | How far either side of your tuning the decoder looks. Raise it (16) if stations call well off frequency. Lower it (4) on a crowded band. |
| **Lock-on averaging (blocks)** | 4 | Raise it (8) for very weak or fading signals: steadier, but slower to start printing |
| **Choose lock-on averaging for each mode** | Off | Turn on if you use both fast and slow Contestia modes |
| **Send start and stop tones** | On | A short tone at each edge of your signal before and after you transmit, so others can tune to you. Leave on. |
| **Send accented characters as two characters** | Off | Leave off: Contestia cannot send accented letters |
| **Tones** and **Bandwidth (custom Contestia mode only)** | 8, 500 Hz | Used only by the mode named plain **CONTESTIA**, for a combination not in the list |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints | Wait a few seconds. Then **REV**. Then check the mode: it may be Olivia, or other numbers. |
| A `?` or a full stop where a letter should be | The other station typed a character Contestia does not have |
| Everything is in capitals | That is Contestia. See "Capitals only" above. |
| It locks onto the wrong station | Lower **Tuning search range**, and click exactly on the one you want |
| Too many errors on a very weak signal | Agree more tones, or go to [Olivia](mode-olivia.md) |

More help: [Troubleshooting](troubleshooting.md).
