# Text colours and fonts

You can choose the background, the text colours and the font of the
received text and of the box you type in to transmit, as in TCIdigi's
and fldigi's **Colours and Fonts** settings. A light background is
easier to read in a bright room; a bigger font helps across the shack.

**Colours…**, above the received text, opens the window. So does
**Text colours and fonts…** at the bottom of the
[Settings](settings.md) window.

Every change shows in the main window at once, and is kept for the next
time you start SimpleDigi. Nothing is sent to the engine: another
SimpleDigi window connected to the same engine keeps its own colours.

## Ready-made colours

The buttons at the top set all the colours at once. Fonts and sizes stay
as they are.

| Button | What you get |
|---|---|
| **SimpleDigi dark** | Light text on a dark background: how SimpleDigi comes |
| **fldigi light** | Black text on cream for receive and pale blue for transmit, with your own transmission in red, as fldigi and TCIdigi have them |
| **Black on white** | Plain black on white, for a bright room |
| **Green screen** | Green text on black, as an old terminal |

Pick one that is close, then change the colours you want different.

## Changing a colour

Click the colour beside its name. A panel opens with a colour wheel, a
set of ready colours and boxes for the red, green and blue values or a
hex code such as `#FFF2BE`. Click outside the panel to close it.

The received text has a colour for each kind of text, so you can tell
them apart at a glance:

| Colour | What it is for |
|---|---|
| **Background** | Behind the received text |
| **Received text** | What was decoded from the station you are tuned to |
| **What you sent** | Your own transmission, shown as it goes out. TCIdigi calls it XMIT. |
| **Control characters** | Characters that are not letters, shown by name, such as `<CR>`. TCIdigi calls them CTRL. |
| **Idle text** | What a DominoEX or Thor station sends in the background while its operator is not typing. It has its own line under the received text. |
| **SimpleDigi's notes** | What SimpleDigi adds in brackets, such as an RxID heard or text that was lost |
| **Calls** | Calls sent after DE, CQ or QRZ. They are underlined; a click puts one in **Call**. |
| **Alert background** | Behind what an [alert](alerts.md) found |

The transmit box has a **Background** and a **Text** colour. What has
been sent is dimmed toward the background, so it still shows which part
has gone out.

**Selected text** is the colour behind text you select with the mouse,
in both.

The sample under each part shows the colours and the font before you
look at the main window.

## Fonts and sizes

Each part has a font list and a size, in points, from 8 to 40.

The first font in the list, **SimpleDigi's fixed-width font**, is Menlo on a Mac,
Consolas on Windows and DejaVu Sans Mono on Linux: whichever the
computer has.

**List only fixed-width fonts** is ticked to begin with. In a
fixed-width font every letter is the same width, so columns of text
line up, as in RTTY pictures, tables and the bulletins some stations
send. Untick it to choose from every font on the computer. A font you
chose stays in the list either way.

If the settings are copied to another computer that does not have the
font, the list says "not on this computer" and the text is shown in
SimpleDigi's font instead.

## Starting again

**Back to SimpleDigi's own** puts every colour, font and size back to
how SimpleDigi comes.

## If something is not right

| What you see | What to do |
|---|---|
| Text you cannot read | Two colours are too close. Choose a ready-made set, then change one colour at a time. |
| Your own transmission does not stand out | Give **What you sent** a colour far from **Received text**, such as red. |
| Columns of text do not line up | Choose a fixed-width font: tick **List only fixed-width fonts** and pick one. |
| The text is too small or too big | Change the size beside the font. |
