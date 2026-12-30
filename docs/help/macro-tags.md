# Macro tags

Every tag a macro can use, with what it sends or does. They are fldigi's
tags and do what fldigi does with them, so macros written for fldigi or
TCIdigi work here. How to make and run macros: [Macros](macros.md).

## How tags work

- A tag is a word in angle brackets: `<CALL>`. Capitals or not, it is the
  same tag.
- A tag that stands for a **value** is replaced by it: `<CALL>` becomes
  `K2ABC`. An empty field gives nothing at all.
- A tag that stands for an **action** (`<TX>`, `<LOG>`, `<AFC:on>`) does it
  and leaves nothing in the text. The line break just before it goes with
  it, so put action tags on lines of their own.
- Some tags take a value after a colon: `<TIMER:60>`, `<MODEM:BPSK63>`.
  Where this page writes `<AFC:on>` and `<AFC:off>`, `<AFC:t>` also works:
  it toggles.
- Something in angle brackets that is no tag, such as `<< K2ABC >>`, is
  sent as it is.

## The other station

From the contact row. See [The log](log.md) for the fields under **More ▾**.

| Tag | Sends |
|---|---|
| `<CALL>` | Their call |
| `<NAME>` | Their name |
| `<QTH>` | Their QTH |
| `<LOC>` | Their locator |
| `<RST>` | The report you give them (**Sent**) |
| `<MYRST>` | The report they gave you (**Rcvd**) |
| `<ST>`, `<PR>` | Their state or province (**More ▾**) |
| `<TX_PWR>` | Their power (**More ▾**), or yours when that is empty |
| `<QSOTIME>` | When the contact began, UTC, as `1432` |

## Your station

Set under **Macros ▾**, **Station details for macros…**.

| Tag | Sends |
|---|---|
| `<MYCALL>` | Your call |
| `<MYNAME>` | Your name |
| `<MYQTH>` | Your QTH |
| `<MYLOC>` | Your locator |
| `<MYSTATE>`, `<MYST>` | Your state |
| `<MYCOUNTY>`, `<MYCNTY>` | Your county |
| `<ANTENNA>` | Your antenna |

## The radio and the log

| Tag | Sends |
|---|---|
| `<FREQ>` | The frequency in kHz, as `14070.150`: the one under **More ▾**, or the radio's |
| `<BAND>` | The band, as `20m` |
| `<MODE>` | The mode, as `BPSK31` |
| `<QSONBR>` | How many contacts your log holds |
| `<NXTNBR>` | That number plus one |

## Date and time

| Tag | Sends, for example |
|---|---|
| `<ZT>` | UTC time: `1432Z` |
| `<LT>` | Local time: `0932L` |
| `<ZD>` | UTC date: `2026-12-04` |
| `<LD>` | Local date |
| `<ZDT>` | UTC date and time: `12/04/26 14:32Z` |
| `<LDT>` | Local date and time, with the time zone |
| `<IZDT>` | UTC date and time, ISO style: `2026-12-04 14:32Z` |
| `<ILDT>` | Local date and time, ISO style, with the offset from UTC |

Each takes a format of your own after a colon, written as for C's
`strftime`: `<ZT:%H:%M>` sends `14:32`, `<ZD:%d %b>` sends `04 Dec`.

## Transmit and receive

| Tag | Does |
|---|---|
| `<TX>` | Keys the radio and sends the text |
| `<RX>` | Returns to receive when the text has been sent |
| `<TX/RX>` | Transmits when receiving; returns to receive when transmitting |
| `<IDLE:5>` | When the macro starts a transmission: sends the mode's idle signal for 5 seconds, then the text. Gives the other station's decoder time to lock on. If the idle is cancelled, or the text cannot be sent, the transmission is ended. |
| `<WAIT:5>` | When the macro starts a transmission: waits 5 seconds before keying |
| `<TUNE:5>` | Sends a tune carrier for 5 seconds first. On its own, it only tunes. The carrier is always switched off at the end, also when the macro is cancelled. 120 seconds at most. |
| `<TIMER:60>` | Runs the macro again 60 seconds after its transmission ends |
| `<SKED:1430>` | Runs the macro at 14:30 UTC: today, or tomorrow if that time has passed. Also `<SKED:143015>` with seconds, and `<SKED:1430:20261225>` with a date. |
| `<ID>` | Writes the mode's name on other stations' waterfalls before this transmission |
| `<CWID>` | Sends DE and your call in Morse after this transmission |
| `<STOP>` | Everything after it is sent as written, tags and all, up to `<CONT>` |
| `<CONT>` | Ends `<STOP>` |

A waiting `<TIMER:>`, `<SKED:>` or `<WAIT:>` shows under the macro buttons
with a **Cancel** button. See [Macros](macros.md).

## Receive switches

| Tag | Does |
|---|---|
| `<AFC:on>`, `<AFC:off>` | AFC on or off |
| `<SQL:on>`, `<SQL:off>` | Squelch on or off |
| `<SQLCH:30>` | Sets the squelch level, 0 to 100 |
| `<REV:on>`, `<REV:off>` | Reverse on or off |
| `<RXRSID:on>`, `<RXRSID:off>` | Listening for RSID on or off |
| `<TXRSID:on>`, `<TXRSID:off>` | Sending RSID on or off |

## Mode and frequency

| Tag | Does |
|---|---|
| `<MODEM:BPSK63>` | Changes the mode. `<MODEM:BPSK63:1500>` also tunes to 1500 Hz. |
| `<GOFREQ:1500>` | Tunes the decoder to 1500 Hz audio |
| `<GOHOME>` | Tunes the decoder to your **Sweet spot** audio frequency (1500 Hz by default, on the **All modes** page of [Settings](settings.md)) |
| `<SRCHUP>`, `<SRCHDN>` | Finds the next signal above or below, as **▶** and **◀** do |
| `<QSY:14070>` | Tunes the radio to 14070 kHz. `<QSY:14070:1500>` also sets the decoder to 1500 Hz. Given a list (`14070;7070`), only the first is used. |
| `<RIGMODE:DIGU>` | Sets the radio's mode, in a name the radio knows |
| `<PUSH>` | Remembers the mode and the decoder's frequency. `<PUSH:m>` only the mode, `<PUSH:f>` only the frequency. |
| `<POP>` | Goes back to what `<PUSH>` remembered |

## Transmit settings

| Tag | Does |
|---|---|
| `<TXATTEN:-6>` | Sets the transmit **Level**, -30 to 0 dB |
| `<WPM:25>` | CW speed in words a minute. `<WPM:25:15>` sends at 25 with the gaps of 15 (Farnsworth). |
| `<RISE:4>` | CW: the rise time of each element, in ms |
| `<PRE:50>`, `<POST:50>` | CW: the delay before and after, in ms |

## The log and the contact fields

| Tag | Does |
|---|---|
| `<LOG>` | Logs the contact when the macro runs |
| `<LOG:text>` | The same, adding the text to the contact's notes |
| `<LNW>`, `<LNW:text>` | Logs the contact once this transmission has been sent. Not when it was aborted or cut short. |
| `<EQSL>` | Sends the contact to eQSL too. `<EQSL:text>` with that card message. See [Online logs](online.md). |
| `<CLRLOG>` | Clears the contact fields once this transmission has been sent. Not when it was aborted or cut short. |
| `<CLRQSO>` | Clears the contact fields now |
| `<CLRRX>` | Clears the received text |
| `<CLRTX>` | Clears the text box |
| `<GET>` | Sends nothing. Fills the contact fields from the macro's text: `$NAME Bob $QTH Paris $LOC JN18`. |

## Contests

The counter and the exchanges are set in the **Contest…** window and under
**Macros ▾**. See [Contests](contest.md).

| Tag | Sends or does |
|---|---|
| `<CNTR>`, `<SERNO>` | The serial number, as `007`. Nothing while it is 0. |
| `<LASTNO>` | The serial number before it |
| `<INCR>`, `<DECR>` | Steps the serial number up or down by one; sends nothing |
| `<XOUT>`, `<X1>` | Your exchange |
| `<XIN>` | The exchange they sent you (**Their exch**) |
| `<CLASS>`, `<FDCLASS>` | Their Field Day class |
| `<SECTION>`, `<FDSECT>` | Their Field Day section |
| `<MYCLASS>`, `<MYSECTION>` | Your Field Day class and section |
| `<XBEG>`, `<XEND>` | Mark the exchange in the text, to be kept with the logged contact |
| `<SAVEXCHG>` | Keeps the whole text as the exchange sent |

## Text from elsewhere

| Tag | Does |
|---|---|
| `<FILE:name.txt>` | Sends the text of a file, up to 16,000 characters. The file must be in the `macros` folder of SimpleDigi's settings folder (or a folder inside it): a full path, or one with `..`, is refused. Tags in the file work too, up to 20 files in one macro. |
| `<COMMENT:text>`, `<#text>` | A note to yourself: removed, nothing sent |

SimpleDigi's settings folder:

| System | Folder |
|---|---|
| macOS | `Library/Application Support/SimpleDigi` in your home folder |
| Windows | `SimpleDigi` in `%APPDATA%` |
| Linux | `~/.config/simpledigi` |

## After the transmission

These do the same as the tag without **@**, but only once the transmission
the macro started has ended. Use them to put things back:

`<@MODEM:>`, `<@GOFREQ:>`, `<@GOHOME>`, `<@RIGMODE:>`, `<@TXRSID:>`,
`<@WAIT:>`, `<@TUNE:>`, `<@PUSH>`, `<@POP>`.

An example: send one over in another mode with RSID, then go back.

```
<PUSH>
<MODEM:MFSK32>
<TXRSID:on>
<TX>
<CALL> de <MYCALL>: trying MFSK32. kn
<RX>
<@TXRSID:off>
<@POP>
```

When the transmission was aborted, only the tags that put things back run;
`<@WAIT:>` and `<@TUNE:>` do not.

`<@FILWID:>`, `<@RIGHI:>`, `<@RIGLO:>`, `<@QSY+:>` and `<@LOCK:>` are not
carried out yet, nor `<@RIGCAT:>` and `<@FLRIG:>`, for the same reasons
as the tags without **@** below.

## Tags SimpleDigi does not carry out

A macro using one of these still runs; the tag is left out and the status
line says so. The button is marked **⚠**.

Not yet:

| Tag | What it would do |
|---|---|
| `<AFTER:>`, `<REPEAT>`, `<UNTIL:>` | Other ways of repeating a macro: use `<TIMER:>` |
| `<QSY+:>`, `<QSYTO>`, `<QSYFM>`, `<QRG:>` | Stepping, storing or writing the radio's frequency: use `<QSY:>` |
| `<FILWID:>`, `<RIGHI:>`, `<RIGLO:>` | Set the radio's filter |
| `<LOCK:>` | Hold the transmit frequency: press **HOLD TX** in the main window instead. See [Tuning in a signal](tuning.md#hold-tx-stay-on-your-own-frequency). |
| `<MODEM>` without a name | The contest form: use `<MODEM:name>` |
| `<PAUSE>`, `<BUFFERED>` | Pause a transmission; send a macro a piece at a time |
| `<TEXT>`, `<VIDEO:>` | Waterfall text: the setting **Write a text in the waterfall** does it for every transmission |
| `<IMAGE:>`, `<AVATAR>` | Send a picture: use **[Send a picture…](messages-pictures.md#sending-a-picture)** instead |
| `<INFO1>`, `<INFO2>` | Send the modem's signal report |
| `<NRSID:>`, `<HS:>` | Send several RSIDs; high-speed Hell |
| `<SAVE>`, `<MACROS:>` | Save or load a macro file |
| Tags starting `<!` | Act at a point inside the transmission |

Left out on purpose:

| Tag | Why |
|---|---|
| `<EXEC>`, `</EXEC>` | Running programs from a macro is a security risk |
| `<RIGCAT:>`, `<FLRIG:>` | SimpleDigi talks to the radio over TCI, Hamlib/rigctld or flrig |
| `<CPS_…>`, `<WAV_…>`, `<GEN_…>` | Speed tests and fldigi's WAV writing; use **Send the text box to a WAV file…** |
| `<ALERT:>` | Use **Alerts…** |
| `<SKED:>` with `<LOCAL>` | `<SKED:>` times are always UTC |
| `<FOCUS>`, `<DIGI>`, `<VER>`, `<DTMF:>`, `<MAPIT>`, `<AUDIO:>`, `<TALK:>`, `<CSV:>`, `<WX>` | fldigi features SimpleDigi does not have |
