# MT63

MT63 is the mode of nets and message handling. It is fast, it corrects
errors, and it shrugs off bursts of noise and interference, because every
character is spread over 64 tones and over several seconds. It even works
with the radio's microphone held to the computer's speaker, which is why
emergency groups use it over FM voice radios and repeaters.

It is wide, and it needs a reasonably strong signal: it is not a
weak-signal mode like [Olivia](mode-olivia.md).

## Which one

The name gives the width, then **S** or **L**: short or long protection
against fading.

| Mode | Speed | Width | Text arrives | Use it for |
|---|---|---|---|---|
| **MT63-500S**, **MT63-500L** | About 50 words a minute | 500 Hz | 6 or 13 seconds late | HF when room is short |
| **MT63-1KS**, **MT63-1KL** | About 100 | 1000 Hz | 3 or 6 seconds late | The usual HF choice: nets and messages |
| **MT63-2KS**, **MT63-2KL** | About 200 | 2000 Hz | 2 or 3 seconds late | VHF and UHF FM, and repeaters |

- **L** spreads each character over twice as long as **S**. It rides
  through longer fades and noise bursts, and text arrives later. Most nets
  use L: **MT63-1KL** on HF, **MT63-2KL** on FM.
- Both stations must use the same width and the same letter.

Before using 1000 or 2000 Hz on HF, check what your licence allows.

## Where it sits

An MT63 signal is a solid block. Nets keep it in a fixed place on the
waterfall so that everyone is tuned without trying:

| Width | Usual place | Fills |
|---|---|---|
| 500 Hz | Centred on 750 Hz | 500 to 1000 Hz |
| 1000 Hz | Centred on 1000 Hz | 500 to 1500 Hz |
| 2000 Hz | Centred on 1500 Hz | 500 to 2500 Hz |

That is: **the bottom edge at 500 Hz**. Turn on **Fix the lowest tone at
500 Hz** and SimpleDigi holds every MT63 mode there, whatever you click.
Some nets say "centred on 1500 Hz" instead; **Fix the signal centre at
1500 Hz** does that. Use what your net uses.

Make sure the radio's filter passes the whole block. A 2000 Hz signal from
500 to 2500 Hz needs a filter at least 2.4 kHz wide, and a narrow CW or
data filter cuts it off.

## Tuning

- With one of the two "fix" settings on, there is nothing to tune:
  stations on the net's dial frequency fall in place.
- Otherwise, click the **middle** of the block, so the yellow lines sit on
  its edges. MT63 finds the signal by itself within a good part of its
  width; exact tuning is not needed.
- **AFC and REV do nothing in MT63.** Both stations must use the same
  sideband: USB, as always.
- When a signal is read, `s/n` shows beside the AFC and SQL switches, and
  `f/o`, how far the station is from your tuning mark.

A station with start tones on sends a steady tone at the bottom edge of
its signal (and usually one at the top) for a few seconds before the
text. That is your cue to tune.

## Receiving

Text arrives late, by the times in the table above, and goes on arriving
for as long after the station stops. Do not transmit the moment the
waterfall goes quiet: wait for the text to finish.

With **SQL** on, nothing prints below the strength set by the slider.
With it off, MT63 prints noise as random letters whenever no station is
there, so most operators leave it on.

## Sending

- MT63 is many tones at once. Like PSK, it goes wide and unreadable when
  overdriven: set the level so the **ALC does not move**, and keep the
  power well down. See
  [Setting receive and transmit levels](levels.md).
- Over an FM radio, set the level so the radio is not driven into
  limiting: a little quieter than speech.
- When you press **RX**, the text still in the pipeline goes out first,
  which takes some seconds. SimpleDigi finishes it before it stops.
- Messages and forms are sent with flmsg: see [NBEMS](nbems.md).

## Settings

On the **MT63** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Fix the lowest tone at 500 Hz** | Off | Holds MT63 with its bottom edge at 500 Hz for receive and send. Turn on for nets that work that way. |
| **Fix the signal centre at 1500 Hz** | Off | Holds MT63 centred on 1500 Hz. For nets that require it. Ignored when the setting above is on. |
| **Send start tones** | On | A steady tone at your bottom edge before the text, so others can tune and their squelch can open |
| **Send the upper start tone as well** | On | Marks your top edge too |
| **Start tone length** | 4 seconds | Shorten to 2 on a busy net to save time. Lengthen through a repeater that is slow to open. 30 seconds at most. |
| **Long receive averaging** | Off | Turn on for weak or fading stations. Locking on takes longer and text is a little later. |
| **Send and receive accented characters** | On | Sends an accented letter as two characters. Both stations should set it the same. |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints from a strong signal | Check S against L and the width. Check both stations are on USB. Check the radio's filter is wide enough. |
| Clicking the waterfall does not move the tuning | One of the two "fix" settings is on |
| Text stops before the end of a message | You stopped listening too soon, or the squelch closed: move the **SQL** slider left |
| Random letters when nobody is sending | Turn **SQL** on |
| You are told your signal is wide or distorted | Too much drive. Turn the transmit level down until the ALC is still. |
| Over FM, stations lose your first words | Lengthen **Start tone length**: the repeater or their squelch is slow to open |

More help: [Troubleshooting](troubleshooting.md).
