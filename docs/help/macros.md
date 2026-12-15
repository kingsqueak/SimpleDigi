# Macros

Macros are the buttons under the text box. Each sends a piece of ready-made
text, with the other station's call, your call, the time and other details
filled in, and can key the radio, return to receive, log the contact or
change the mode as it goes. Most of a contact can be made with them.

SimpleDigi's macros use fldigi's tags, so fldigi's and TCIdigi's macro files
can be brought in as they are.

## Running a macro

- **Click** the button, or
- press **F1** to **F12** for the buttons of the bank shown (on a Mac
  hold **fn** as well; see [The main window](main-window.md)).

**Right-click** a button to edit it. Point at a button to see its text.

## Banks

The macros are kept in four banks of twelve, as fldigi's four rows of F1
to F12. The buttons show one bank at a time.

- The button beside **Macros ▾** shows the bank, **Bank 1** to **Bank 4**.
  Click it for the next bank; after **4** comes **1** again.
- **F1** to **F12** run the macros of the bank shown.
- A slot with no macro has no button, so a bank of five macros shows five
  buttons. Each button keeps its key: a macro in slot F7 is run by F7
  even when F5 and F6 are empty.
- A bank with no macros at all says so, where the buttons would be.

SimpleDigi remembers the bank shown when you close it.

## The macros you start with

| Button | What it sends |
|---|---|
| **CQ** | `CQ CQ CQ de` your call three times `pse k`, then back to receive |
| **Answer** | Their call twice `de` your call twice `kn`, then back to receive |
| **QSO** | Starts transmitting with their call `de` your call, and stays on the air |
| **Me** | Your name, QTH, locator, power and antenna |
| **Over** | `btu` their call `de` your call `kn`, then back to receive when all is sent |
| **73** | Thanks them by name, signs off with `sk`, then back to receive |
| **Log** | Logs the contact |
| **T/R** | Transmits when receiving; returns to receive when transmitting |

**QSO**, **Me** and **Over**, clicked one after another, make a complete
over: each is added after the one before. Change any of them to suit you:
the **Me** macro, for one, says "Rig here is ..." until you put your radio
in.

The details they fill in come from two places:

- the other station's: the contact row (**Call**, **Name**, **Sent** and
  the rest);
- yours: **Macros ▾**, then **Station details for macros…**. Fill these in
  once: callsign, name, QTH, locator, antenna, power, state and county. The contest
  **Counter** is there too.

## How a macro sends its text

A macro decides by its tags what happens to its text:

| The macro has | What happens |
|---|---|
| `<TX>` | Keys the radio and sends the text. The radio stays on the air, and what you type next goes out too, until **RX**, **Ctrl+R** or a macro with `<RX>` |
| `<TX>` and `<RX>` | Keys, sends, and returns to receive when the text has all gone out |
| Neither, while you are receiving | The text goes into the text box, for you to check and send |
| Neither, while you are transmitting | The text is added to what is being sent |
| `<RX>` alone, while transmitting | The text is added, then the radio returns to receive |

Anything waiting in the text box goes out ahead of a transmitting macro's
own text, so you can type an answer while the other station is still
sending and then press the macro.

That is why **Me** and **Over** have no `<TX>`: they are meant to follow
**QSO** in the same over.

A macro that keys the radio does nothing while transmit is locked; the
status line says "transmit is locked: press Unlock TX first".

## Editing a macro

There are two ways: right-click a button to edit that one, or open the
macro editor to edit any of them.

### The macro editor

**Macros ▾**, then **Edit macros…**. It has:

- a **tab for each bank**, with the number of macros it holds (**Bank 2
  (5)**). It opens at the bank shown under the text box.
- in each tab, the **twelve slots**, F1 to F12, unused ones marked
  "(unused)". Pick one to edit it on the right: its **label**, its
  **text**, a yellow note when it uses a tag SimpleDigi does not carry
  out, and **Clear this slot**, which empties it and takes its button
  away.
- at the right, **Tags, by example**: every tag SimpleDigi carries out, in
  groups (your station, date and time, transmit and receive, the log…),
  each with an example and what it sends or does. **Click a tag** to put it
  in the macro where the cursor is. An action tag, such as `<TX>` or
  `<LOG>`, is put on a line of its own. Change the example's value to suit:
  `<TIMER:60>` can be `<TIMER:30>`. Type in **Find a tag** to narrow the
  list.

To fill an empty slot, pick it and type a label or a text: its button
appears as you type. Changes are kept as you type; **Close** or Escape
closes the editor. **?** or F1 opens this page.

### A button's own panel

Right-click the button. A panel opens with:

- the **label** on the button;
- the **text** it sends, tags and all;
- a short reminder of the most used tags;
- a yellow note when it uses a tag SimpleDigi does not carry out;
- **Remove this macro**, which empties its slot.

Close the panel by clicking elsewhere; the changes are kept then.

A simple macro of your own, for a reply with the time:

```
<TX>
<CALL> de <MYCALL>: the time here is <ZT>, thanks for the call.
<RX>
```

Put each action tag (`<TX>`, `<RX>`, `<LOG>` and the rest) on a line of its
own. The line break before such a tag is removed with it, so it does not
become an empty line on the air.

Every tag is listed in [Macro tags](macro-tags.md).

## Adding, importing and exporting

All under **Macros ▾**:

| Item | What it does |
|---|---|
| **Edit macros…** | Opens the macro editor: see above |
| **Import fldigi or TCIdigi macros (.mdf)…** | Reads a macro file. Its macros **replace** yours, in all four banks: fldigi's first row of F1 to F12 becomes bank 1, its second row bank 2, and so on. Your name, locator and antenna are taken from fldigi's settings beside it, if you have not filled them in here. |
| **Export as an fldigi macro file (.mdf)…** | Writes your macros as a file fldigi or TCIdigi can read, each bank as one of fldigi's rows |
| **Add a macro** | Puts a new macro in the first unused slot of the bank shown, for you to edit. When the bank is full it says so. |
| **Station details for macros…** | Your call, name, QTH and the rest, which the tags send |
| **Contest counter back to its start** | Puts the serial number back to where your contest starts. See [Contests](contest.md). |
| **Send a picture…** | Not a macro; see [Sending a picture](messages-pictures.md#sending-a-picture) |
| **Send the text box to a WAV file…** | Not a macro; see [Recording and playing audio](recording.md) |

fldigi's files are in the `macros` folder of its settings folder (`.fldigi`
in your home folder, `fldigi.files` on Windows), TCIdigi's in `.tcidigi`.
The import opens there when it finds one.

## Buttons marked ⚠

A few of fldigi's tags are not carried out by SimpleDigi: some not yet,
some on purpose (running programs, for one). A button whose text uses one
is marked **⚠**. Point at it to see which tags and why. When it runs, those
tags are left out, the rest works, and the status line names what was left
out.

After an import, the status line says how many buttons are marked.

## Timers and schedules

Some tags make a macro wait or come back:

- `<TIMER:60>` runs the macro again 60 seconds after its transmission
  ends: a CQ that repeats until someone answers.
- `<SKED:1430>` runs it at 14:30 UTC.
- `<WAIT:5>` waits 5 seconds before keying.

While one of these is waiting, a line under the macro buttons says what
and when, such as "CQ again in 23 s", with a **Cancel** button. **ABORT**,
**RX**, **TX**, **Lock** and any other macro cancel it too. A repeat is
not made after a transmission that ended badly (aborted, or stopped by the
time limit), or while transmit is locked. Nor are the contact logged or its
fields cleared (`<LNW>`, `<CLRLOG>`): the other station may not have had the
whole of it.

> Check the rules of your licence before leaving a repeating CQ running:
> many require an operator at the station.

## When a macro does not work

| What happens | Try this |
|---|---|
| "transmit is locked: press Unlock TX first" | Press **Unlock TX** |
| It sends an empty space where a call or name should be | The field is empty: fill in the contact row, or **Station details for macros…** |
| The text goes into the box instead of on the air | The macro has no `<TX>`. Add it on a line of its own at the start, or press **TX**. |
| The radio stays on the air after it | The macro has no `<RX>`. Press **RX**, or add `<RX>` at the end. |
| "left out …" in the status line | It uses a tag SimpleDigi does not carry out; see [Macro tags](macro-tags.md) |
| `<LOG>`: "no call to log" | Put the call in **Call** first |
| Imported macros look wrong | Import replaces the whole set; import again from another file, or edit the buttons |
| A macro I had has gone | It may be in another bank: click the bank button, or look through the tabs of **Edit macros…** |
| F5 does nothing | The bank shown has no macro in slot F5 |

More help: [Troubleshooting](troubleshooting.md).
