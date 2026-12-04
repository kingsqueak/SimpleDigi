# Olivia

Olivia is the mode for when nothing else gets through. It prints clean
text from a signal you cannot hear and can barely see, through fading,
static crashes and interference. It pays for that with speed: Olivia is
slow, and text arrives a few seconds late, a few letters at a time.

It is also forgiving to tune. A click anywhere near the signal is enough.

## Reading the name

An Olivia mode is named by two numbers: **tones / width**.
**OLIVIA-8/250** uses 8 tones in 250 Hz. Both stations must use the same
two numbers.

| Change | What happens |
|---|---|
| **More tones**, same width | Slower, and reads weaker signals |
| **More width**, same tones | Faster, takes more room, stands up better to fading |

## Which one

| Mode | Speed | Text appears every | Use it for |
|---|---|---|---|
| **OLIVIA-8/250** | About 15 words a minute | 2 seconds | The usual choice on HF today: narrow and very robust |
| **OLIVIA-4/250** | About 20 | 1 second | A little faster, for signals that are not so weak |
| **OLIVIA-8/500** | About 30 | 1 second | The older standard. Comfortable chat when there is room. |
| **OLIVIA-16/500** | About 20 | 2 seconds | Weaker signals than 8/500, same room |
| **OLIVIA-4/125**, **OLIVIA-8/125** | About 10 and 7 | 2 and 4 seconds | The narrowest. Very slow. |
| **OLIVIA-16/1K**, **OLIVIA-32/1K** | About 40 and 25 | 1 and 2 seconds | Long, difficult paths, where 1000 Hz is allowed |
| **OLIVIA-8/1K** | About 60 | Half a second | Fast, for nets on a good path |
| The **2K** modes | Faster again | | VHF and FM, or where 2000 Hz is allowed |
| **OLIVIA-64/500**, **64/1K**, **64/2K** | About 7, 15 and 30 | 8, 4 and 2 seconds | Extreme weak-signal work |

Speeds are rough. Olivia sends upper and lower case and all the usual
signs, all at the same speed.

To look for a contact, try **OLIVIA-8/250** with the radio's dial on
14.0725 MHz or 7.0725 MHz, USB, and the tuning mark at 1500 Hz.

## Tuning

- **Click the middle of the signal.** That is all. Olivia searches either
  side of where you are tuned and locks on by itself: about 125 Hz either
  side for 8/250, 250 Hz for 8/500.
- **AFC does nothing in Olivia**, and is not needed.
- When text prints, two readings show for a few seconds beside the AFC
  and SQL switches: `s/n`, the signal's strength, and `f/o`, how far the
  station is from your tuning mark. If `f/o` is large, click nearer the
  signal: your reply goes out where **you** are tuned, and the other
  station has to find it.
- If a good signal prints nothing, press **REV**.

A station with **start and stop tones** on shows a short tone at each
edge of its signal before and after it transmits: they mark exactly where
it is and how wide. Fit the yellow lines to them.

Not sure which Olivia it is? Count is hard by eye. Use the station's
**RSID**, or turn on **SigID**: see [Signals heard](signals-heard.md).

## Receiving

Olivia sends text in blocks: a few letters at once, then a pause. Nothing
at all prints for the first few seconds of a transmission while the
decoder locks on. This is normal. Be patient before you decide a signal
does not read.

Keep **SQL on**. With it off, Olivia prints a steady trickle of random
letters from plain noise. Set the slider low: Olivia reads signals well
below what the waterfall shows.

## Sending

- Keep transmissions short and plain. At 15 words a minute a long macro
  takes minutes.
- Olivia is a single tone at full strength all the time: **continuous
  full power**. Run the radio at half its rating or less. See
  [Setting receive and transmit levels](levels.md).
- After you press **RX** the last block still has to go out, and then the
  stop tones. SimpleDigi finishes them before it stops.
- **Send an RSID.** There are many Olivia modes that look alike, and the
  other station cannot guess yours. See
  [Choosing a mode](choosing-a-mode.md).

## Settings

On the **Olivia** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Tuning search range** | 8 | How far either side of your tuning the decoder looks. Raise it (16) if stations call well off frequency. Lower it (4) on a busy band, when it locks onto a neighbour. |
| **Lock-on averaging (blocks)** | 4 | Raise it (8) for very weak or fading signals: steadier, but slower to start printing |
| **Choose lock-on averaging for each mode** | Off | Turn on if you use both fast and slow Olivia modes: each gets about 8 seconds of averaging |
| **Send start and stop tones** | On | Leave on. They let others tune to you. |
| **Send and receive accented characters** | On | Sends an accented letter as two characters. Both stations need it on. |
| **Tones** and **Bandwidth (custom Olivia mode only)** | 8, 500 Hz | Used only by the mode named plain **OLIVIA**, for a combination not in the list. Use the named modes when you can. |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints | Wait ten seconds. Then **REV**. Then the mode is wrong: tones and width must both match. |
| Random letters all the time | Turn **SQL** on |
| It locks onto the wrong station | Lower **Tuning search range**, and click exactly on the one you want |
| A weak station prints, then stops, then prints | Move the **SQL** slider left, and raise **Lock-on averaging** |
| The other station answers off your frequency | It clicked beside your signal. Leave **Send start and stop tones** on so it can see your edges. |
| It works, but far too slowly | Agree a faster mode: fewer tones or more width |

More help: [Troubleshooting](troubleshooting.md).
