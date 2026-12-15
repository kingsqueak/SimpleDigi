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
| MFSK (MFSK16, 32, 64 and 128), Thor (THOR11, 16, 22, 25, 32, 44 and 56), IFKP, FSQ | Pictures in colour or grey, sent between text |
| Hellschreiber (every Hell mode) | The Hell text as a paper strip wrapped into lines, each drawn twice (see [Hellschreiber](mode-hell.md)); it goes on for as long as you receive |
| WEFAX | Weather maps and satellite pictures, one fax line at a time |

A new picture replaces the last one in the tab. **Save as PNG…** keeps the
one shown as a picture file. Save a picture you want before the next one
starts.

> A Thor picture can come out shifted sideways, depending on where the
> signal falls in the receiver. The picture itself is fine; the start of
> each line is just in the wrong place.

## Sending a picture

Press **Send a picture…** on the **Picture** tab (it is also in the menu
beside the macros). The window follows the mode chosen in the main window:
choose the mode first.

1. **Choose a picture…**: a PNG, JPEG, BMP, GIF or WebP file.
2. Choose its **Size**, and **Grey** where the mode offers it. The preview
   shows exactly what will be sent, and the line under it how long it
   takes. Grey takes a third of the time of colour in MFSK and THOR.
3. Press **Send**. Transmit must be unlocked (**Unlock TX**). SimpleDigi
   sends the picture, then the text box in the modes that send one after
   it, and goes back to receive. If you are
   already transmitting, the picture goes out at the next chance.

| Mode | What is sent |
|---|---|
| MFSK16, 32, 64 and 128 | Any size: the picture is kept whole, scaled down to fit. Then the text box. |
| THOR11, 16, 22, 25, 32, 44 and 56 | Only their own sizes: the picture is cropped from the middle to the shape of the size. Then the text box. |
| IFKP | 160 x 120, or a 59 x 74 portrait that goes out as your **avatar**, which other stations show beside your call. Then the text box. |
| FSQ | 160 x 120 in colour or 120 x 150 in grey, as a message **To** a call or to `allcall` (everyone). Your call must be set, and the other station needs its directed calling (**FSQCALL**) on. |
| WEFAX | In grey, one fax line for each row, at the mode's **Lines per minute** (120 in WEFAX576, 60 in WEFAX288, unless you changed it). The picture keeps its shape, so a tall one takes long. |

Pictures take a while: a 320 x 240 colour picture in MFSK16 is about four
minutes. If a picture would take longer than the **Longest transmission**
allowed (5 minutes unless you changed it), the window says so and offers
to allow longer, up to 30 minutes; otherwise the transmitter would stop
part-way. Choose a
smaller size if you can: a long transmission is more likely to be spoiled
by fading, and it keeps the frequency busy.

A picture is sent as plain sound, not error corrected like the text:
noise on the way shows as speckles, whatever you send.

## When it does not work

| What happens | Try this |
|---|---|
| The Messages tab stays empty | Only the modes above send messages. Plain PSK, RTTY or CW text is in **Receive**. |
| No picture appears, though the station is sending one | Check the mode: pictures come only in the modes above, and only when the decoder is on the signal from the start of the picture |
| **Choose a picture…** cannot be pressed | The mode chosen in the main window sends no pictures. Choose one from the table under "Sending a picture". |
| **Send** cannot be pressed | The line beside it says why: press **Unlock TX**, lock transmit in the other window that holds it, or allow a longer transmission. A picture that takes more than 30 minutes cannot be sent: choose a smaller size, or a faster mode. |
| "That file could not be read as a picture" | Save it again as PNG or JPEG in another program, and choose that |
| A fax or Hell picture slants | With a sound card, your card's clock may run a little fast or slow: set **Input clock correction** on the **Engine** page of [Settings](settings.md). The sending station's clock can do it too, and then nothing on your side cures it. |
| The picture is smeared or speckled | The signal was weak or faded |
| The picture was replaced before you saved it | It cannot be brought back. Save each picture as soon as it is complete. |

More help: [Troubleshooting](troubleshooting.md).
