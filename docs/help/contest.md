# Contests

Contest mode makes SimpleDigi keep up with a contest's pace. It:

- adds the fields for what the other station sends you (the exchange) to
  the contact row;
- warns you when you have already worked a station (a dupe);
- counts your serial number;
- writes the Cabrillo file the contest asks you to send in afterwards.

It does not keep score. The contest's own log checker works the score out
from your Cabrillo file.

**Contest…**, at the end of the contact row, opens the Contest window.
Changes there take effect at once.

## Before the contest

1. Read the contest's rules: what to send, and which bands and modes.
2. Open **Contest…** and choose the **Contest**.
3. Fill in **What you send**, as the line under the list tells you.
4. Set up macros that send your exchange (see below) and try them into a
   dummy load.
5. When the contest begins, press **Start the contest**.

**Start the contest** does three things: it turns contest mode on, puts
the serial number back to its start, and counts dupes from that moment.
Contacts made before it are not dupes and are not in the Cabrillo file.

> If you never press **Start the contest**, every contact in your log
> counts for dupes, including last year's.

## The contests

| Contest | What you send | Worked again when |
|---|---|---|
| **ARRL Field Day** | Your class and section, as 2A ENY | Once a band in each of CW, phone and digital |
| **Winter Field Day** | Your class and section, as 1H ENY | Once a band in each of CW, phone and digital |
| **ARRL RTTY Roundup** | The report and your state or province; outside the USA and Canada, a serial number | Once a band |
| **CQ WPX RTTY** | The report and a serial number from 001 | Once a band |
| **CQ WW RTTY DX** | The report and your CQ zone, with state or province in the USA and Canada, as 05 NY | Once a band |
| **NAQP RTTY** | Your first name and state, province or country, as CHRIS NY | Once a band |
| **Other contest** | The report, a serial number and whatever else its rules ask | Once a band in each of CW, phone and digital |

For a contest not in the list, pick **Other contest** and type its
**Cabrillo name** exactly as the contest's rules give it, such as
BARTG-RTTY.

## What you send

| Field | What goes in it |
|---|---|
| **My exchange** | What you send besides the report and the number: your state, zone, or name and state |
| **My class** | Field Day only: as 2A; Winter Field Day: as 1H |
| **My section** | Field Day only: your ARRL or RAC section, as ENY; DX outside the USA and Canada |

A red line says so when a class or section is not one the contest knows.

The serial number has its own part of the window:

| Field | What it does |
|---|---|
| **Next number** | The number the next contact gets. It steps on by one each time you log a contact. Change it here if it gets out of step. |
| **starts at** | Where the number begins: 1 in nearly every contest |
| **Digits** and **Leading zeros** | With 3 digits and leading zeros, 7 is sent as 007, which is what most RTTY contests expect |

## In the main window

With contest mode on, a second row appears under the contact row:

| Field | What goes in it |
|---|---|
| **Their nr** | The serial number they sent you |
| **Their exch** | The rest of what they sent: state, zone, name |
| **Class**, **Section** | In Field Day, their class and section, as 3A EMA |

Only the fields the chosen contest uses are shown. Beside them a line
reminds you what you send, such as "CQ WPX RTTY · you send 599 007".

The report they send goes in **Rcvd** as usual. In most contests it is
always 599, and it is already there.

To fill a field from the received text, right-click the word: see
[The log](log.md).

## Dupes

As soon as a call is in the **Call** field:

| What you see | What it means |
|---|---|
| The call in **green**, "new in this contest" | Work it |
| The call in **amber**, "DUPE: worked 14:22 on 20m in this contest" | You have worked it on this band (and, where the contest counts them apart, in this kind of mode) |

A dupe can still be logged, and should be if the other station insists:
dupes cost nothing in most contests, and the log checker sorts them out.

In a contest, the call must match exactly: K2ABC/P is another station
than K2ABC.

## Macros for a contest

The contest tags put your exchange into a macro, so each contact is two
or three key presses:

| Tag | What it sends |
|---|---|
| `<CNTR>` | Your serial number, as 007 |
| `<XOUT>` | **My exchange** |
| `<MYCLASS>`, `<MYSECTION>` | Your Field Day class and section |
| `<XIN>` | **Their exch**, to read it back |
| `<LOG>` | Sends nothing: logs the contact |

A CQ WPX RTTY set might be:

| Key | Macro |
|---|---|
| CQ | `<TX>CQ TEST <MYCALL> <MYCALL> CQ<RX>` |
| Exchange | `<TX><CALL> 599 <CNTR> <CNTR><RX>` |
| Thanks | `<TX><CALL> TU <MYCALL> QRZ<LOG><RX>` |

The number goes up by itself when the contact is logged. The whole list
of tags is in [Macro tags](macro-tags.md), and how to make a macro in
[Macros](macros.md). To put the number back, use **Macros ▾**, **Contest
counter back to its start**.

## JTTY

In [JTTY](mode-jtty.md) the exchange is part of the mode. Choosing ARRL
Field Day or ARRL RTTY Roundup with contest mode on sets JTTY to that
contest's exchange; any other choice, or contest mode off, sets it back
to ordinary contacts.

## The Cabrillo file

After the contest, the organisers want your log as a Cabrillo file.

1. In the Contest window, fill in the **Cabrillo file** part. The
   contest's rules say which **Operator**, **Band**, **Mode**, **Power**
   and other categories apply to you. **Assisted** means you used spots,
   such as the [DX cluster](cluster.md), to find stations.
2. For ARRL contests, put your section in **Location**.
3. Press **Export Cabrillo…** and choose where to save the file.
4. Open the file in a text editor and look it over (see below).
5. Send it in as the rules say, usually through a web page.

The file holds the contacts logged **with contest mode on** since you
pressed **Start the contest**. To send in other contacts, select them in
the Log window and use **Export ▾**, **Cabrillo (for a contest)…** there.

Before you send it, check:

- every line that starts `QSO:` has the exchange the contest expects, in
  both directions;
- the `CATEGORY-` lines match the entry you mean to make;
- `CLAIMED-SCORE:` is empty. That is accepted; fill it in by hand if the
  rules demand it.

Most contests have a web page that checks a Cabrillo file before you
submit it. Use it: SimpleDigi's Cabrillo files have been checked by its
own tests, not yet by the organisers' checkers.

## When something is not right

| What you see | What to do |
|---|---|
| No second row in the main window | Tick **Contest mode** in the Contest window |
| Everything shows as a dupe | **Start the contest** was not pressed, so old contacts count. Press it. |
| The number is one out | Set **Next number** in the Contest window |
| The number is sent as 7, not 007 | Tick **Leading zeros**, with **Digits** at 3 |
| "No contacts for … since the contest began" | The contacts were logged with contest mode off, or before the start. Select them in the Log window and export from there. |
| "Type the contest's Cabrillo name first" | **Other contest** needs its name: see the contest's rules |
