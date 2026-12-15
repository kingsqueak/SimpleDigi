# The log

SimpleDigi keeps your contacts in an ordinary ADIF file, the format every
logging program reads. A contact is written to the file the moment you log
it: there is nothing to save.

## The contact row

Between the waterfall and the received text is the row for the contact you are making:

| Field | What goes in it |
|---|---|
| **Call** | The other station's call. It is turned to capitals as you type. |
| **Name** | Their name |
| **QTH** | Their town |
| **Loc** | Their locator (grid square), 4 or 6 characters, such as FN42 or FN42ab |
| **Sent** | The report you gave them. Starts at 599. |
| **Rcvd** | The report they gave you. Starts at 599. |

**More ▾** holds the fields used less often:

| Field | What goes in it |
|---|---|
| **State** | Their US state or Canadian province |
| **County** | Their county |
| **Their power** | In watts |
| **Time on (UTC)** | When the contact began. Set by itself when you type the call; type over it (HH:MM) if you are logging later. |
| **Frequency** | Leave it empty and the radio's frequency is logged. Type one, in MHz, when no radio is connected. |
| **Notes** | Anything else, several lines if you like |

## Filling the fields from the received text

You rarely need to type:

| Do this in the received text | What happens |
|---|---|
| Click an underlined call | It goes into **Call** |
| Double-click a call | It goes into **Call** |
| Double-click a locator | It goes into **Loc** |
| Right-click a word | A menu: **Use as call**, **Use as name**, **Use as QTH**, **Use as locator**, **Use as RST received** |

To take several words, as for a two-word town, select them first and then
right-click. Names and towns are tidied: BOB becomes Bob.

When a call goes in, [call lookup](lookup.md) can fill the name, town and
locator for you.

## Worked before?

As soon as there is a call, its colour and the line under the row tell you
whether you have worked the station:

| What you see | What it means |
|---|---|
| The call in **green**, "not in the log" | A station you have never worked |
| The call in **amber**, "already on 20m PSK31" | You have worked it on this band in this mode |
| "new mode on 20m" | Worked on this band, but not in this mode |
| "new on 20m" | Worked, but not on this band |

The line also says how many times you have worked the station and when
the last time was, with the country, the zones, and the distance and
bearing: see [Looking up a call](lookup.md).

A station signing portable is the same station: PA/K2ABC and K2ABC/P both
count as K2ABC.

## Logging the contact

Press **Log contact**. The contact goes into the log and the fields are
cleared for the next one. The status line confirms it: "Logged K2ABC on
20m PSK31".

Only the call is needed. SimpleDigi adds the rest:

- the start time, from when you typed the call, and the end time, now, both
  in UTC;
- the frequency and band, from the radio;
- the mode;
- the country and zones of the call;
- your own call and locator.

**Clear** empties the fields without logging.

A macro can log too: `<LOG>` in a macro logs the contact, so a "73" macro
can sign off and log in one press. See [Macro tags](macro-tags.md).

> With no radio connected, and nothing typed in **Frequency**, the contact
> is logged without a frequency or band, and the confirmation says "(no
> frequency: no radio)". Online logs want a band, so type the frequency in
> **More ▾** first.

## The Log window

**Log…**, in the top bar, opens the list of your contacts, the newest at the top. The line
above the list says how many there are and which file they are in.

| Column | What it shows |
|---|---|
| **UTC** | The date and time the contact began |
| **Call**, **Band**, **Mode**, **MHz** | Who, and where |
| **Sent**, **Rcvd** | The reports |
| **Name**, **QTH**, **Country** | About the station |
| **Sent to** | The online logs the contact has gone to: QRZ, eQSL |

Click a contact to select it. Hold Shift or Ctrl (Cmd on a Mac) to select
several.

| Button | What it does |
|---|---|
| **New…** | Starts a new, empty log file and uses it from now on |
| **Open…** | Uses another ADIF file from now on |
| **Merge…** | Adds the contacts of another ADIF file to this log |
| **Online…** | Sets up call lookup, the online logs and PSK Reporter. See [Online logs and PSK Reporter](online.md). |
| **Send selected** | Sends the selected contacts to the online logs you have set up |
| **Export ▾** | Writes a copy for another program |
| **Delete selected** | Removes the selected contacts. Press it a second time to confirm. |

The list cannot be searched or sorted, and a contact cannot be changed
once logged. To correct one, delete it and log it again with the right
time typed in **Time on**, or correct it in a logging program.

> **Delete selected** cannot be undone. Export a copy first if in doubt.

At the bottom of the window:

- **My locator** is your own grid square. It is written to every contact
  and is what distances are measured from. Set it once.
- **Update** fetches the newest country file, the list that says which
  country and zones a call belongs to. New prefixes are issued a few times
  a year; update now and then.

Your own call comes from [Settings](settings.md): search there for "Your
callsign".

## Where the log is kept

Unless you chose another with **New…** or **Open…**, the log is the file
`logbook.adi` in SimpleDigi's settings folder:

Before it rewrites the log (a delete, a merge, an upload mark), SimpleDigi
keeps the file as it was in `logbook.adi.bak`. If the log cannot be read,
nothing is written to it, and logging says so until the file can be read again.

| System | Folder |
|---|---|
| macOS | `~/Library/Application Support/SimpleDigi` |
| Windows | `%APPDATA%\SimpleDigi` |
| Linux | `~/.config/simpledigi` |

Keep a copy of this file with your backups. It is your whole log.

## Bringing in an old log

To carry on from the log of another program, export it from that program
as ADIF, then use **Merge…** and pick the file. The message says how many
contacts were added.

Merging the same file twice does no harm. A contact with the same call,
band and mode, starting within two minutes of one already in the log, is
left out.

**Open…** is different: it switches to another file and leaves the present
one alone. Use it to keep separate logs, for a club call for instance.

> **New…** with the name of a file that exists replaces that file. Give a
> new log a new name.

## Exporting

**Export ▾** writes the selected contacts, or the whole log when none is
selected:

| Choice | Use it for |
|---|---|
| **ADIF (for another logger)…** | Any logging program, Logbook of The World's TQSL, a club's log check |
| **CSV (for a spreadsheet)…** | A spreadsheet |
| **Text (to read or print)…** | Reading or printing |
| **Cabrillo (for a contest)…** | A contest entry. See [Contests](contest.md). |

## When something is not right

| What you see | What to do |
|---|---|
| "Type the call first" | The **Call** field is empty |
| "The mode is not known yet" | The engine is not connected. See [The Events window](events.md). |
| Contacts are logged with no band | No radio is connected: type the frequency in **More ▾** |
| No distance or bearing | Set **My locator** in the Log window |
| The country is wrong or missing | Press **Update** in the Log window. Calls signing /MM or /AM have no country. |
| "The log … could not be read" | The file is in use or cannot be opened. Nothing can be logged until it can: **Log contact** answers "Not logged" and leaves the contact in its row. Put the cause right (close another program that has the file open, for example) and press **Log contact** again: the file is tried again each time. |
