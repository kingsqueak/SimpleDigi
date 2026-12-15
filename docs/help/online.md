# Online logs and PSK Reporter

The Online window sets up everything SimpleDigi does over the internet for
your log:

- [looking calls up](lookup.md) on QRZ.com or HamQTH.com;
- sending each contact to your **QRZ logbook** and to **eQSL**;
- passing each contact to **another logging program** on your computer;
- telling **PSK Reporter** which stations you hear.

To open it, press **Log…** in the main window, then **Online…** in the Log
window.

> Nothing in this window is kept until you press **Save**. The
> exceptions are the two PSK Reporter switches, which work at once.

## Your logins

User names are kept with SimpleDigi's settings. Passwords and the QRZ key
are kept in your system's own safe store: the Keychain on a Mac, the
Credential Manager on Windows, the desktop's keyring on Linux. The window
says which. On Linux without a keyring, they are kept only until
SimpleDigi closes, and the window says what to install.

**From TCIdigi…** fills the fields from the settings of TCIdigi or fldigi,
if you used either on this computer. Check them, then press **Save**.

## The QRZ logbook

1. On QRZ.com, open **My Logbook**, then **Settings**, and copy the
   logbook's **API key**.
2. Paste it into **Logbook API key**.
3. Press **Test the API key**. It answers with the logbook's call and how
   many contacts it holds. Nothing is added.
4. Tick **Send each logged contact to my QRZ logbook**.
5. Press **Save**.

The logbook's call must be the same as your call in SimpleDigi. The QRZ
**User** and **Password** above the key are for lookups only: the logbook
needs just the key.

## eQSL

1. Type your eQSL **User** (your call) and **Password**.
2. If your eQSL account has more than one location, type the **QTH
   nickname** of the one you are at. Otherwise leave it empty.
3. Change the **Card message** if you like. It is printed on the card;
   `{CALL}`, `{NAME}` and `{MODE}` are replaced with the contact's.
4. Tick **Send each logged contact to eQSL**.
5. Press **Save**.

A macro can send a card with its own message: see `<EQSL>` in
[Macro tags](macro-tags.md).

## Another logging program

If you keep your main log in another program, SimpleDigi can hand it each
contact as you log it, the same way WSJT-X does. Log4OM, MacLoggerDX,
N1MM, GridTracker and the Wavelog and Cloudlog gateways all take it.

1. Tick **Send each logged contact by UDP**.
2. Leave **Address, port** at `127.0.0.1` and `2237` for a program on
   this computer.
3. In the other program, turn on its WSJT-X connection, with the same
   port.
4. Press **Save**.

For a logging program on another computer, type that computer's address.

## What happens when you log a contact

After **Log contact**, a notice says where the contact went:

```
K2ABC: UDP to 127.0.0.1:2237 · QRZ logbook ✓ · eQSL ✓
```

Sending is done in the background: you can carry on with the next
contact at once. In the Log window, the **Sent to** column shows where
each contact has gone.

When a service cannot be reached, the notice says so, in red, and the
contact is **not** tried again by itself. To send it later:

1. Open the Log window.
2. Select the contacts with nothing, or not everything, under **Sent
   to**.
3. Press **Send selected**.

Contacts already sent to a service are skipped, so selecting too many
does no harm. This is also how to send contacts made before you set a
service up.

SimpleDigi does not send to Logbook of The World, Club Log or HRDLog. For
those, export the log as ADIF from the Log window (**Export ▾**) and give
the file to TQSL or to the service's upload page.

## PSK Reporter

[PSK Reporter](https://pskreporter.info) is a web site with a map of who
hears whom. Stations all over the world send it the calls they decode.
When you report, others can see that their signal reaches you; and when
you want to know where **your** signal goes, call CQ, then look up your
own call on the site's map a few minutes later.

To take part:

1. Set your call and locator: in the main window, **Macros ▾**, then
   **Station details for macros…**. A few words about your **Antenna**
   there are shown with your reports.
2. In the Online window, tick **Report the stations I hear to PSK
   Reporter**.
3. Type **Your radio** if you like, and press **Save** to keep it.

The line under the switch shows how it is going:

| The line says | What it means |
|---|---|
| Not reporting. | The switch is off |
| Not reporting: Your callsign is not set | Set it in the station details |
| Not reporting: Your locator is not set | Set it in the station details: 4 or 6 characters, such as FN42 or FN42hn |
| Reporting: 12 sent (last at 14:35), 3 waiting. | All is well. Reports go out every five minutes. |
| Last send failed: … | No internet at that moment. It tries again at the next five minutes. |

What is reported:

- A call is reported when a station sends it **twice** after DE, CQ or
  QRZ, as in `CQ CQ de K2ABC K2ABC`. One copy could be a decoding error,
  and a wrong call on the map helps no one. These are the calls underlined
  in the received text.
- Each contact you log is reported too, with its locator.
- With **Also the stations read in the signal browser** ticked, the calls
  read in the [signal browser](signals-heard.md#reporting-to-psk-reporter)
  are reported as well, by the same rule: every PSK, RTTY or CW station
  on the waterfall, not only the one you are tuned to. It starts off.
- A call is reported once on each band in 30 minutes.
- Nothing is reported unless the radio's frequency is known, so a sound
  card with no radio control reports nothing.

Reporting carries on while the Online window is closed. SimpleDigi does
not show the map or who heard you: for that, use the web site.

## When something is not right

| What you see | What to do |
|---|---|
| "Sending to the QRZ logbook needs its API key" | Paste the key, or untick the switch |
| "the API key was not accepted" | Copy the key again from QRZ.com. The logbook's call must be your call. |
| "The contact has no station call" | Your call is not set: [Settings](settings.md), "Your callsign" |
| "eQSL needs the date, time, band and mode" | The contact was logged without a frequency. See [The log](log.md). |
| "QRZ logbook already had it" | Not a fault: it was there already, and is marked as sent |
| The other logging program gets nothing | Check that it listens for WSJT-X on the same port, and that no other program is using that port |
| Calls nobody sent show under your call on PSK Reporter | Noise in the signal browser was read as a call. Untick **Also the stations read in the signal browser**, or raise the browser's **Squelch**. |
| Nothing I hear shows on PSK Reporter | Look at the line under the switch. Stations must send their call twice; and the map takes a few minutes. |
