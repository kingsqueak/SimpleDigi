# Received text

The **Receive** tab, under the contact row, shows what the decoder reads.
This topic covers the colours, picking calls and names out of the text,
and keeping the text: saving it once, or capturing it to a file as it
arrives.

## The colours

| Colour | What it is |
|---|---|
| White | Text received from the station you are tuned to |
| Red | Your own transmission, as it goes out |
| Light blue, underlined | A callsign SimpleDigi recognised in the text. Click it to put it in **Call**. |
| Grey | Control characters the station sent |
| Amber, slanted, in brackets | A gap: "[…40 lost…]" means text was received but not shown, for example while this window was not connected to the engine |
| Dark yellow background | Something an [alert](alerts.md) was waiting for: your call, a station you watch for, or a word |

## Idle text

DominoEX and Thor carry a second, slower text beside what the operator
types: the *idle text*, which the other station sets up and which goes
out in the background while they are not typing (often their call,
name and program). It is not shown in the received text, where it would
break up the words the station types. A line of its own, in pale blue,
opens under the received text while it arrives, with the newest
characters at the right, and closes after half a minute without any.

While you transmit, the line shows your own idle text as it goes out,
marked **Your idle text**. You set yours in **Settings** (see
[Settings](settings.md)).

These are the colours SimpleDigi comes with. **Colours…** above the text
changes them, and the font and its size: see
[Text colours and fonts](text-look.md).

The text follows the newest line as it arrives. Scroll back to read
something earlier, and it stays where you put it; scroll to the bottom
again to follow.

## Putting words into the contact

You rarely need to type a call or a name.

| Do this | What happens |
|---|---|
| Double-click a callsign | It goes into **Call**. The box turns green if the station is new to your log, amber if already logged on this band and mode. |
| Double-click a locator (FN42, JO62qm) | It goes into **Loc** |
| Click an underlined call | Same as double-clicking it |
| Right-click a word | A menu: **Use as call**, **Use as name**, **Use as QTH**, **Use as locator**, **Use as RST received** |
| Select a few words, then right-click | The selection is used, for example a two-word QTH |

Names and places get a capital letter by themselves. When you pick a word
as QTH and the QTH box already ends with a space, the word is added to it,
so a town of two words can be picked a word at a time.

When a call is picked and you have set up [call lookup](lookup.md), the
call is looked up at once and the empty fields are filled in.

## Copying

Select text with the mouse and use **Copy** in the right-click menu, or the
usual copy keys.

## The buttons above the text

| Button | What it does |
|---|---|
| **Clear** | Empties the received text. It is cleared in the engine too, so every window connected to it sees it cleared. |
| **Alerts…** | A sound and a highlight when your call, a station you watch for, or a word appears. See [Alerts](alerts.md). |
| **Colours…** | The background, colours and font of the received text and the transmit box. See [Text colours and fonts](text-look.md). |
| **Save…** | Saves the text shown here to a text file, once |
| **Capture…** | Adds everything received from now on to a text file, until you stop it |
| **■ Capture** | Shown while capturing. Click it to stop. |

## Saving the text

**Save…** asks where, and writes the text as it is shown at that moment.
The pane keeps only so much: on a long session the oldest text has gone
from it. For a full record, use capture.

## Capturing to a file

**Capture…** asks for a file, then adds every received character to the
end of it, as it arrives. A file you have used before is added to, never
replaced, so one file can hold weeks of operating.

Whenever the mode or the frequency changes, or after five quiet minutes, a
line marks the time (UTC), the frequency and the mode:

```
--- 2026-12-04 14:32:07Z  14.071500 MHz  BPSK31 ---
CQ CQ de K2ABC K2ABC pse k
```

Capture stays on until you click **■ Capture**, also when you close
SimpleDigi and start it again. Only received text is written, not your
own transmissions.

> Capture is the way to keep a record of a net, a bulletin or a band
> opening. It costs nothing to leave on.

## If the text is not right

| What happens | Try this |
|---|---|
| Random letters between overs | Turn **SQL** on. See [Tuning in a signal](tuning.md). |
| Rubbish all the time | Wrong mode, or the decoder is beside the signal. See [Tuning in a signal](tuning.md). |
| RTTY text all in capitals is hard to read | Turn on **Show received text in lower case** on the **All modes** page of [Settings](settings.md) |
| Text stops in mid-word | The signal faded or the squelch closed; lower the **SQL** slider a little |
| A call is not underlined | Only calls SimpleDigi is sure of are underlined. Double-click it instead. |
| Double-clicking a call does nothing | The word did not look like a call or a locator; right-click it and choose **Use as call** |

More help: [Troubleshooting](troubleshooting.md).
