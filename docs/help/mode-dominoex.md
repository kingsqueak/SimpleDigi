# DominoEX

DominoEX is an easy chat mode for the lower HF bands. It hops between 18
tones and reads the **step** from each tone to the next, so it does not
need exact tuning and does not mind a radio that drifts. It handles the
echoes and fading of 160 and 80 metres at night well, and it is quick for
its width.

It does not correct errors: on a weak signal some letters come out wrong.
When that gets in the way, move to [Thor](mode-thor.md), the same idea
with error correction.

## Which one

The number is the speed. Lower is slower and reads weaker signals.

| Mode | Speed | Width | Use it for |
|---|---|---|---|
| **DOMEX8** | About 50 words a minute | 280 Hz | Everyday chat on the low bands. Start here. |
| **DOMX11** | About 70 | 195 Hz | Faster and narrower, on a steadier path |
| **DOMX16** | About 100 | 280 Hz | Fast typists, good signals |
| **DOMX22** | About 140 | 390 Hz | Sending prepared text on a good path |
| **DOMEX4**, **DOMEX5** | About 25 and 30 | 140 and 195 Hz | Weak signals, heavy static |
| **DOMX44**, **DOMX88** | Very fast | 1550 Hz | Experimental; strong signals only |
| **DOMEXM** (Micro) | A few words a minute | 36 Hz | Very slow, very narrow: for experiments on the lowest bands |

Any character on the keyboard can be sent. Lower case goes fastest.

## Tuning

- **Click the middle of the signal**, so it sits between the yellow lines.
  Near enough is good enough.
- **AFC does nothing in DominoEX**, and is not needed. A station that
  drifts slowly stays readable.
- If a signal that looks right prints nothing, press **REV**.
- DominoEX and Thor look alike on the waterfall. Use the station's
  **RSID**, or **SigID**, to tell which it is: see
  [Signals heard](signals-heard.md).

## Receiving

Text appears almost as it is sent: there is no error correction to wait
for. The signal's strength shows beside the AFC and SQL switches as
`s/n`.

**SQL** hides noise letters between transmissions. Set the slider low for
weak stations.

## The idle text

When a DominoEX operator stops typing but stays on transmit, the station
sends a short **idle text** in the background, over and over: usually a
call and a locator. SimpleDigi shows it on a line of its
own at the bottom of the Receive pane, marked **Idle text**, so it never
breaks up what the operator types. The line goes away half a minute after
the last character. While you transmit it shows your own, marked **Your
idle text**.

Yours is **Idle text (sent while you are not typing)**, on the
**DominoEX** page of [Settings](settings.md). Put your call and locator
there. Left empty, the program's name is sent.

## Error correction

DominoEX has an optional error correction, the one the program MultiPSK
uses. It is off to begin with.

- It makes the text cleaner and about half as fast.
- **Both stations must set it the same.** With it on you read only
  stations that have it on; with it off, only plain DominoEX.
- An **RSID** from the other station sets it for you.
- With it on, accented letters and some signs are lost: plain text only.

For error correction, [Thor](mode-thor.md) is the better choice: more
stations have it, and it keeps every character.

## Sending

DominoEX sends one tone at full strength all the time: **continuous full
power**. Run the radio at half its rating or less. See
[Setting receive and transmit levels](levels.md).

Press **RX** when you have finished, or end a macro with `<RX>`.

## Settings

On the **DominoEX** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Idle text (sent while you are not typing)** | Empty | Your call and locator |
| **Error correction (MultiPSK compatible)** | Off | See above. Turn on only when the other station uses it. |
| **Receive filter width (x signal width)** | 2 | Lower it towards 1 to shut out a strong station right beside the one you are reading |
| **Filter the signal before decoding** | On | Leave on |
| **Fade in and out at start and end** | On | Leave on: it keeps clicks off your signal |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints, or rubbish | **REV**. Then the mode: it may be Thor, or another speed. Then **Error correction**: it must match the other station's. |
| Wrong letters now and then | Normal on a weak signal. Agree a slower DominoEX, or move to Thor. |
| Random letters between transmissions | Turn **SQL** on |
| A line marked **Idle text** under the received text | That is the other station's idle text, sent while its operator is not typing |
| A strong neighbour spoils the copy | Lower **Receive filter width**, and narrow the radio's filter |

More help: [Troubleshooting](troubleshooting.md).
