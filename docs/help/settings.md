# Settings

The **Settings** button, at the top left of the main window, opens every
setting SimpleDigi has: the engine's, each mode's, and this program's own.
Most stations change a handful and leave the rest. This topic shows how to
find a setting, what the window tells you about it, and which ones are
worth a look.

> Every setting is set for ordinary operating to begin with. Leave one
> alone until you have a reason to change it.

## The window

At the left, the pages; at the right, the settings of the page chosen.

| Page | What is on it |
|---|---|
| **This program** | Which engine to connect to, and whether to start and stop it. These take effect the next time SimpleDigi starts. |
| **Engine** | The radio, the sound card, transmit limits and level, your locator and antenna, PSK Reporter, flmsg, flamp and flarq, listening |
| **All modes** | Settings several modes share: your callsign, identification, the lowest and highest audio frequency, the signal browser |
| A page for each mode | **PSK**, **RTTY**, **CW** and the rest: that mode's own settings |
| **RSID** | Listening for and sending RSID. See [Signals heard](signals-heard.md). |
| **Signal identification (SigID)** | See [Signals heard](signals-heard.md) |

A number beside a page's name says how many settings on it are not at
their default. It is a quick way to see what you have changed.

A change on a mode's page is sent to the engine at once, and the mode
starts again with it. On the **Engine** page, some settings are only what
the engine starts with (the mode, the carrier, the audio source), and a
line at the top of the page says so.

## Finding a setting

Type in **Search all settings**, at the top left. Every setting whose name
or description has all the words you typed is shown, from every page, with
the page it is on. Clear the box to go back to the pages.

Searching for a word that describes what you want works best: `filter`,
`speed`, `callsign`, `idle`.

## Reading a setting

Each setting has:

- its **name**, in bold;
- a line or two saying **what it does and when to change it**;
- in small print, its key (the name the engine knows it by, useful when
  asking for help) and, once it has been changed, what its default is;
- at the right, the **switch**, **list** or **box** that sets it, and, once
  it has been changed, a **Default** button that puts it back.

Pointing at a box shows the values it takes and the usual range.

Two kinds of message can appear under a setting:

| Message | Meaning |
|---|---|
| Yellow: "Unusual value: most stations use … to …" | The engine takes it, but it is outside what most stations use. Fine if you meant it. |
| Red | The engine refused the value, and says why. The setting keeps its old value. |

A switch or a list takes effect as soon as you change it. A box takes
effect when you press Enter or click elsewhere.

## The settings most stations change

| Setting | Page | Why |
|---|---|---|
| **Your callsign** | All modes | Used by the Morse ID, FSQ and the macros. Also set under **Macros ▾**, **Station details for macros…** |
| **Your locator** | Engine | For PSK Reporter, the log and distances |
| **Send my call in Morse after each transmission** | All modes | If your licence asks you to identify in every transmission |
| **Lowest audio frequency for a signal** and **Highest audio frequency for a signal** | All modes | Set them to your radio's filter, such as 200 and 2800 Hz, so you never tune or transmit where the radio cuts the audio off |
| **Listen for RSID** | RSID | To be told the mode of stations that announce it |
| **Report stations to PSK Reporter** | Engine | To let stations see where they are heard. Needs your callsign and locator. |
| **Report the signal browser's stations too** | Engine | To report every station the signal browser reads. Turn it off when the band is noisy. |
| **Longest transmission** | Engine | Raise it from 5 minutes for long picture or fax sends |
| **Show received text in lower case** | All modes | RTTY in lower case is easier to read |
| **Idle text** | DominoEX, Thor | What the other station sees while you are not typing |

## Bringing settings over from fldigi or TCIdigi

If you used fldigi or TCIdigi, **Import from fldigi or TCIdigi…**, under the
pages, brings over the settings you changed there: your call, CW speed,
idle text and the like.

1. Click **Import from fldigi or TCIdigi…**. SimpleDigi finds their settings
   by itself.
2. A list shows each setting that would change, from what it is here to
   what you had there. Settings you never changed there keep SimpleDigi's
   defaults and are not listed.
3. Untick any you do not want.
4. Click **Bring them over**, or **Cancel**.

Lines above the list say what could not be brought over and why. Your
logbook and accounts are never read. The macros come over separately:
**Macros ▾**, **Import fldigi or TCIdigi macros (.mdf)…** in the main
window. See [Macros](macros.md).

## When you cannot change a setting

The settings are shown but cannot be changed when this window is not
connected to the engine, or is monitor-only. A line at the top of the
window says which. Connect, or start SimpleDigi again, and open
**Settings** once more.

## Where the settings are kept

In SimpleDigi's settings folder, which also holds the macros folder:

| System | Folder |
|---|---|
| macOS | `Library/Application Support/SimpleDigi` in your home folder |
| Windows | `SimpleDigi` in `%APPDATA%` |
| Linux | `~/.config/simpledigi` |

If `ui.json` is damaged, SimpleDigi says so, keeps it as `ui.json.bad` and
starts with the defaults.

`engine.json` holds the engine's settings and `ui.json` this program's,
your macros and your station details. Copy the folder to keep them safe or
to move them to another computer. Change them in this window rather than
by hand.
