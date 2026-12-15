# NBEMS: flmsg, flamp and flarq

NBEMS (Narrow Band Emergency Messaging System) is a set of free programs
for passing written messages by radio, used by emergency communication
groups. The programs do the message handling and leave the radio work to
a modem program, usually fldigi. SimpleDigi can take fldigi's place:

| Program | What it does |
|---|---|
| **flmsg** | Fills in, sends and receives message forms: ICS-213, Radiogram, plain text and many more |
| **flamp** | Sends a file to many stations at once, in numbered blocks, so that each can ask for the blocks it missed |
| **flarq** | Sends a file to one station, which confirms each part |

They are not part of SimpleDigi: get them from the fldigi project
(w1hkj.org) and install them on the **same computer** as SimpleDigi.

## Turning it on

It is off until you turn it on:

1. Close fldigi if it is running. The two cannot both serve the message
   programs.
2. Open **Settings** and search for "flmsg".
3. On the **Engine** page, tick **Work with flmsg, flamp and flarq**. It
   works at once.
4. Start flmsg, flamp or flarq. They find SimpleDigi by themselves, as
   they find fldigi.

Leave the two port settings beside the switch (7322 and 7362) alone
unless you changed them in the message programs.

## Sending

**Unlock transmit in SimpleDigi first**: press **Unlock TX**, see
[Transmitting](transmit.md). The message programs transmit through
SimpleDigi and under its rules. While transmit is locked, what they give
to send is thrown away, and a red notice says so. It is not sent later.
**RX** or **ABORT** in SimpleDigi also throws away what a message program still had
waiting to send, so the radio does not key again by itself.

Then work in the message program as its own help describes. In flmsg:
write the message and press **AutoSend**. SimpleDigi goes to transmit,
sends, and returns to receive.

The message programs can choose the mode themselves, and usually do:
flmsg and flamp have a mode list of their own. The modes offered are
those that carry every character without change. Your net decides
which; these are the usual ones:

| Path | Usual modes |
|---|---|
| VHF or UHF FM, through a voice radio | [MT63-2KL](mode-mt63.md), or [PSK](mode-psk.md) as BPSK250 and BPSK500 |
| HF, good signals | BPSK125, MT63-1KL |
| HF, poor signals | [Olivia 8/500](mode-olivia.md), [MFSK32](mode-mfsk.md), [Thor](mode-thor.md) |

A long message in a slow mode can run past SimpleDigi's time limit for
one transmission. If a send stops short with "the time limit was
reached", raise **Longest transmission** in [Settings](settings.md).

## Receiving

Nothing needs doing. Everything SimpleDigi decodes is passed to the
message programs, and the text also shows in the received text as usual:
a flmsg message there starts with `[WRAP:beg]` and ends with
`[WRAP:end]`.

When a whole flmsg message has arrived:

| If | Then |
|---|---|
| flmsg is running | The message is handed to it, and a notice says "Received an flmsg message and handed it to flmsg." |
| flmsg is not running | The message is saved to a file, and the notice says where. Open it with flmsg later. |

Saved messages go where fldigi puts them, so flmsg finds them:

| System | Folder |
|---|---|
| macOS, Linux | `~/.nbems/WRAP/recv` |
| Windows | `NBEMS.files\WRAP\recv` in your user folder |

SimpleDigi does not start flmsg for you. Have it running before traffic
is expected.

A message that stops before its end, because the signal faded, is given
up after a minute. Ask the sender to send it again.

## Things to know

- The message programs work with the first decoder: the one in the main
  window.
- They must run on the same computer as SimpleDigi.
- Tested on the air: flmsg and flamp. flarq has been tested only on the
  bench.
- KISS, which fldigi offers for packet programs, is not in SimpleDigi.

## When something is not right

Notices from this part of SimpleDigi are also kept in
[the Events window](events.md).

| What you see | What to do |
|---|---|
| The message program cannot connect, or nothing happens when it sends | Tick **Work with flmsg, flamp and flarq** in Settings |
| A red notice: "flmsg/flamp/flarq: ARQ port 7322: …" | Another program has the port, nearly always fldigi. Close it; SimpleDigi tries again every ten seconds. |
| "…asked to transmit, but transmit is locked" | Press **Unlock TX**, then send again from the message program |
| "…asked to transmit, but no radio is connected" | See [Connecting your radio](connect-radio.md) |
| "…gave text to send but did not start a transmission for it…" | The message program handed over text and did not ask to transmit within ten seconds, so the text was dropped rather than sent later by surprise. Send again from the message program. |
| "Something that looks like a web page tried to use the NBEMS ports…" | A web page in your browser tried to reach the message programs' ports, and was refused. If it was a script of your own, it must send XML-RPC with `Content-Type: text/xml`. |
| "An flmsg message stopped before its end: given up." | The signal was lost part way. Ask for a repeat, or agree on a sturdier mode. |
| The message arrives but flmsg reports a checksum error | Characters were damaged on the way. Ask for a repeat; a slower or sturdier mode helps. |
