# Thor

Thor is a chat mode for hard conditions: weak signals, fading, static,
and radios that drift or are not tuned exactly. It hops between 18 tones
and reads the **step** from each tone to the next, not the tones
themselves, so being some hertz off frequency does not matter. On top of
that it corrects errors.

It is [DominoEX](mode-dominoex.md) with error correction added: a little
slower, and much cleaner on a poor path.

## Which one

The number is the speed. Lower is slower and reads weaker signals.

| Mode | Speed | Width | Use it for |
|---|---|---|---|
| **THOR16** | About 58 words a minute | 280 Hz | Everyday chat on a difficult band; pictures. Start here. |
| **THOR11** | About 40 | 195 Hz | A step slower and narrower; pictures |
| **THOR8** | About 28 | 280 Hz | Low bands at night: weak signals, static, drift |
| **THOR4**, **THOR5** | About 14 and 18 | 140 and 195 Hz | The weakest signals. Text arrives several seconds late. |
| **THOR22** | About 78 | 390 Hz | Fast chat on a fair path; pictures |
| **THOR25**, **THOR32**, **THOR44**, **THOR56** | Faster | 450 to 1000 Hz | Good paths, VHF; pictures |
| **THOR25x4**, **THOR50x1**, **THOR50x2**, **THOR100** | Fast | 900 to 1800 Hz | Fast modes with stronger error correction and long protection against fading, for messages and files |
| **THORM** (Thor Micro) | A few words a minute | 36 Hz | Very slow, very narrow: for experiments on the lowest bands |

Any character on the keyboard can be sent. Lower case goes fastest.

## Tuning

- **Click the middle of the signal**, so it sits between the yellow lines.
  Near enough is good enough: a few tones' width of error is tolerated.
- **AFC does nothing in Thor**, and is not needed. A station that drifts
  slowly stays readable.
- If a signal that looks right prints nothing, press **REV**.
- Thor and DominoEX look alike on the waterfall. Use the station's
  **RSID**, or **SigID**, to tell which it is: see
  [Signals heard](signals-heard.md).

## Receiving

Text appears a second or two late, more in the slow modes, because the
error correction works over a stretch of signal.

While a signal is read, two readings show beside the AFC and SQL
switches: `s/n`, its strength, and `err`, how hard the error correction
is working. A low `err` means comfortable copy; when it climbs towards
100 % the text is about to break up.

**SQL** hides noise letters between transmissions. Set the slider low for
weak stations.

## The idle text

When a Thor operator stops typing but stays on transmit, the station
sends a short **idle text** in the background, over and over: usually a
call and a locator. SimpleDigi shows it on a line of its
own at the bottom of the Receive pane, marked **Idle text**, so it never
breaks up what the operator types. The line goes away half a minute after
the last character. While you transmit it shows your own, marked **Your
idle text**. It tells you who
is there before they have typed a word.

Yours is **Idle text (sent while you are not typing)**, on the **Thor**
page of [Settings](settings.md). Put your call and locator there. Left
empty, the program's name is sent.

## Pictures

**THOR11**, **THOR16**, **THOR22**, **THOR25**, **THOR32**, **THOR44** and
**THOR56** can carry a picture between text; the other Thor modes cannot. The station's text shows a short
marker such as `pic%S`, and the picture is drawn line by line in the
**Picture** tab, in colour or grey, from 59 by 74 dots (the small
"avatar" some stations send with their call) up to 640 by 480. Press
**Save as PNG…** to keep it.

Like all pictures here it is sent as plain sound, with no error
correction: noise shows as speckles.

> A Thor picture often comes out shifted sideways, with its left edge
> somewhere in the middle. The picture is whole; only the start of each
> line is in the wrong place.

To send one, see [Sending a picture](messages-pictures.md#sending-a-picture).

## Sending

Thor sends one tone at full strength all the time: **continuous full
power**. Run the radio at half its rating or less. See
[Setting receive and transmit levels](levels.md).

When you press **RX**, the text still in the error correction goes out
first; SimpleDigi finishes it before it stops.

## Settings

On the **Thor** page of [Settings](settings.md). Most never need
changing.

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Idle text (sent while you are not typing)** | Empty | Your call and locator |
| **Receive filter width (x signal width)** | 2 | Lower it towards 1 to shut out a strong station right beside the one you are reading |
| **Filter the signal before decoding** | On | Leave on |
| **Fade in and out at start and end** | On | Leave on: it keeps clicks off your signal, and lets the other station read a picture's marker |
| **Tone edge shaping** | 4 ms | Leave as it is. 0 makes a wider signal. |
| **Detect start of transmission** | On | Leave on: the first words print without noise in front |
| **Better guessing of unclear tones**, **Use signal strength in error correction** | On | Leave on: both improve weak-signal copy |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints | **REV**. Then the mode: it may be DominoEX, or another Thor speed. Use RSID or SigID. |
| Text breaks up, `err` is high | The signal is too weak for this speed: agree a slower Thor |
| Random letters between transmissions | Turn **SQL** on |
| A line marked **Idle text** under the received text | That is the other station's idle text, sent while its operator is not typing |
| A strong neighbour spoils the copy | Lower **Receive filter width**, and narrow the radio's filter |
| A picture is shifted sideways | See the note under "Pictures" |

More help: [Troubleshooting](troubleshooting.md).
