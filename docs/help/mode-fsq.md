# FSQ

FSQ is a chat mode made for leaving the station on. Stations sit on one
agreed frequency all day; anyone can call anyone else **by callsign**, ask
their station a question, or leave a message. It is slow, about as fast as
relaxed typing, and it is built for the lower HF bands, where signals fade
and arrive by more than one path.

It is one mode with one name, **FSQ**. Nothing in it corrects errors, but
each transmission carries a check on the sender's callsign, so a call you
see listed is a call that was really sent.

## What it is like

| | FSQ |
|---|---|
| Width | About 300 Hz |
| Speed | Five speeds, from 1.5 to 6. You choose how fast you send; your receiver reads every speed without being told. |
| Where it sends | **Always at 1500 Hz** on the waterfall, wherever you click |
| Characters | Everything on the keyboard. **Lower case is quicker**: small letters take half the time of capitals. |
| AFC, REV | Not used. Neither does anything in FSQ. |

Because everyone sends at 1500 Hz, an FSQ channel is a dial frequency that
everybody sets the same, with the radio on USB. The usual ones are
3.594 MHz, 7.104 MHz and 10.144 MHz. Set the dial, leave the tuning mark
at **1500**, and you are on the channel.

> A click on the waterfall moves only where you **listen**. Your
> transmission stays at 1500 Hz. To answer a station that is off the
> channel, move the radio's dial, not the tuning mark.

## Before you start

On the **All modes** page of [Settings](settings.md), fill in **Your
callsign**. FSQ puts it at the front of everything you send, and uses it
to spot what is sent to you. Without it nobody can call you.

On the **FSQ** page, fill in **Your location (reply to @)**, and leave
**Directed calling (FSQCALL)** on.

## Calling and chatting

You do not type your own call: SimpleDigi adds it, with its check code.
Start with **who it is for**, then the text.

| To | Type | What goes out |
|---|---|---|
| Call one station | `k2xyz good evening bob` | Your call, then `k2xyz good evening bob` |
| Talk to everyone on the channel | `allcall net starts in 5 min` | Your call, then the text. Every station shows it. |
| Call CQ | `cqcqcq` and whatever you like after it | The same, to everyone |

Type, press **TX**, and end with **RX** (or use a macro that ends with
`<RX>`). Keep each transmission to a line or two: the channel is shared.

Type callsigns in lower case, yours and theirs. The match is exact, so
`K2XYZ` does not reach a station whose call is set as `k2xyz`. **Use my
call in lower case** is on to begin with, which makes yours lower case
whatever you typed in Settings.

## What you see

In the **Receive** tab, everything decoded prints as it arrives, with dim
markers such as `<bot>` and `<eot>` at the start and end of each
transmission. That is the whole channel, whoever it is for.

The **Messages** tab picks out what matters to you. See
[Messages and pictures](messages-pictures.md).

| Row | What it is |
|---|---|
| `fsq rx` | Text sent to you, or to all stations |
| `fsq heard` | A station was heard, with the time and how strong it was. Every station that transmits is listed, whoever it was calling. |
| `fsq reply` | A station asked your station a question. The text of the row is the answer to send. See below. |
| `fsq alert` | A station sent you an alert message |
| `fsq file` | A station left you a message to keep. The text is in the row. |

A transmission addressed to some other station appears only in
**Receive**, not in **Messages**.

## Asking another station a question

Put a sign straight after the callsign, with no space. The other
station's program answers by itself if it is FSQCALL or fldigi; you do not
need the operator to be there.

| Type | You are asking | The answer |
|---|---|---|
| `k2xyz?` | How well do you hear me? | Your signal report at their station, such as `snr=-5 db` |
| `k2xyz$` | Who have you heard? | Their list of stations heard |
| `k2xyz@` | Where are you? | Their location |
| `k2xyz&` | What is your message of the day? | Their standing message |
| `k2xyz^` | What program are you running? | Its name and version |
| `k2xyz#` and a message | Keep this message for the operator | `ack` when it is stored |
| `k2xyz>` or `k2xyz<` | Send faster, or slower | Their new speed |

The signal report is the useful one: `k2xyz?` tells you in a few seconds
whether a path is open, without anyone touching a keyboard at the other
end.

## When a station asks yours

**SimpleDigi never transmits by itself.** When a question arrives for
you, the answer is worked out and put in the **Messages** tab as an
`fsq reply` row, with `to=` the station that asked. Nothing is sent.

To answer, type the row's text and send it, like anything else. It
already starts with the other station's call. For a `?` it reads like
`k2xyz snr=-8 db`.

If you leave the station unattended, questions go unanswered. Stations
that expect an automatic answer will take you for out of range.

| Sign received | The reply row holds |
|---|---|
| `?` | Their signal report at your station |
| `$` | Your list of stations heard |
| `@` | **Your location (reply to @)** from Settings |
| `&` | **Reply to a message query (&)** from Settings |
| `^` | `SimpleDigi` and its version |
| `#` | `ack`; the message itself is in an `fsq file` row |

A message left with `#` is kept only in the **Messages** list, which
holds the latest 500 rows and is emptied when SimpleDigi closes. Copy out
anything you need.

A request to send faster or slower is obeyed at once: your sending speed
steps up or down, and stays there until you next change a setting.

## Pictures

A picture sent to you or to all stations is drawn in the **Picture** tab
as it arrives. FSQ pictures are sent as plain sound, with no protection:
expect noise and streaks on anything but a strong signal. To send one,
see [Sending a picture](messages-pictures.md#sending-a-picture).

## Settings

On the **FSQ** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Sending speed (baud)** | 4.5 | How fast you send. **6** on a strong, steady path. **3** or **2** when the other station loses parts of your text to fading; **1.5** for the weakest paths. |
| **Directed calling (FSQCALL)** | On | Adds the check code to your call. Without it other stations do not list you, their programs do not answer you, and your text does not reach their message lists. Turn off only for plain chat with a program that lacks FSQCALL. |
| **Use my call in lower case** | On | Leave on: FSQ calls are written in lower case |
| **Your location (reply to @)** | Empty | A town and locator, such as `Springfield FN32` |
| **Reply to a message query (&)** | Empty | A short standing note, such as `qrv 40m evenings` |
| **Drop stations from the heard list after** | Never | Set 30 or 60 minutes so the list you send for a `$` shows who is on now |
| **Tone smoothing (blocks)** | 4 | Raise to 5 or 6 on a noisy band when stations send slowly. Lower to 3 if fast stations print with missing letters. |
| **Tone confirmations needed** | 3 | Raise to 4 or 5 if noise prints stray letters. Lower again if fast stations lose letters. |
| **Add date and time to saved messages** | On | Puts the time of arrival above a message left with `#` |
| **Add saved messages to the end of the file** | On | Leave it. SimpleDigi lists these messages in the **Messages** tab and writes no file, so it only changes how a message is marked. |

## SQL

With **SQL** on, printing starts when a transmission's start marker is
heard or the signal rises above the slider, and stops at the end of the
transmission. On a quiet channel this keeps the Receive tab free of
noise letters. Turn it off to dig out a station too weak to open it.

## When it does not work

| What happens | Try this |
|---|---|
| Nobody answers, and no program replies to `?` | Check **Your callsign** is set, **Directed calling** is on, the dial is on the channel, and the radio is on USB |
| A station calls you and nothing appears in Messages | It typed your call in capitals, or differently from how you set it. Its text is still in **Receive**. |
| A station you hear is never listed as heard | It is sending without FSQCALL, so there is no check code to trust |
| You clicked a signal, and your answer went out somewhere else | FSQ always sends at 1500 Hz. Move the dial so the station sits at 1500. |
| Letters missing from a fast station | Lower **Tone smoothing** to 3 and **Tone confirmations needed** to 3 |
| Stray letters between transmissions | Turn **SQL** on, or raise **Tone confirmations needed** |
| The other station loses parts of your text | Lower **Sending speed** |
| A station asked for your report and got nothing | SimpleDigi does not answer by itself: send the text of the `fsq reply` row |

More help: [Troubleshooting](troubleshooting.md).
