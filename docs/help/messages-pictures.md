# Messages and pictures

Most modes send plain text, which appears in the **Receive** tab. Some send
more: messages with a sender and a recipient, bulletins, and pictures.
Those go into the two tabs beside **Receive**: **Messages** and
**Picture**.

## The Messages tab

A list of the messages decoded, the newest at the top:

| Column | What it shows |
|---|---|
| Time | When it was received, your local time |
| Kind | What sent it and what sort of message it is, such as `navtex bulletin` or `fsq rx` |
| Hz | The audio frequency it was heard on |
| Text | The message, and under it in small print any details that came with it |

What lands here:

| Mode | Messages |
|---|---|
| FSQ | Messages sent to you or to all stations, requests (a reply, a file), and the stations heard, with their signal reports |
| IFKP | The stations heard, with their signal reports |
| NAVTEX and SITOR-B | Each bulletin whole, from its header to its end, with its station, subject and number |
| WEFAX | A line for each fax that came in clearly |
| JTTY | Each message, as WSJT-X lists them. A message still being received is updated in place as more arrives. |

The list keeps the latest 500 messages. The text of a message also appears
in the **Receive** tab as it is decoded; the list gathers it in one place.

> SimpleDigi never answers a message by itself. When an FSQ station asks
> for a reply, you send it, the way you send anything else.

What each mode's messages mean is in the topic for that mode:
[FSQ](mode-fsq.md), [IFKP](mode-ifkp.md),
[Navtex and SITOR-B](mode-navtex.md), [WEFAX](mode-wefax.md) and
[JTTY](mode-jtty.md).

## The Picture tab

A picture being received is drawn here, line by line, as it arrives. The
line at the top says what it is, its size, and whether it is still
**receiving** or **complete**.

| Mode | What you see |
|---|---|
| MFSK (MFSK16 to MFSK128), Thor, IFKP, FSQ | Pictures in colour or grey, sent between text |
| Hellschreiber (every Hell mode) | The Hell text as a paper strip wrapped into lines, each drawn twice (see [Hellschreiber](mode-hell.md)); it goes on for as long as you receive |
| WEFAX | Weather maps and satellite pictures, one fax line at a time |

A new picture replaces the last one in the tab. **Save as PNG…** keeps the
one shown as a picture file. Save a picture you want before the next one
starts.

> A Thor picture can come out shifted sideways, depending on where the
> signal falls in the receiver. The picture itself is fine; the start of
> each line is just in the wrong place.

Sending pictures is not in the main window yet.

## When it does not work

| What happens | Try this |
|---|---|
| The Messages tab stays empty | Only the modes above send messages. Plain PSK, RTTY or CW text is in **Receive**. |
| No picture appears, though the station is sending one | Check the mode: pictures come only in the modes above, and only when the decoder is on the signal from the start of the picture |
| A fax or Hell picture slants | With a sound card, your card's clock may run a little fast or slow: set **Input clock correction** on the **Engine** page of [Settings](settings.md). The sending station's clock can do it too, and then nothing on your side cures it. |
| The picture is smeared or speckled | The signal was weak or faded |
| The picture was replaced before you saved it | It cannot be brought back. Save each picture as soon as it is complete. |

More help: [Troubleshooting](troubleshooting.md).
