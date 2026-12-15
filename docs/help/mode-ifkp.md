# IFKP

IFKP is a keyboard chat mode from the makers of FSQ, made for ordinary
contacts: you type, the other station reads, you take turns. It is slow
and steady, forgives a radio that drifts or is tuned a little off, and
copes well with the fading of the lower HF bands. It can also carry small
pictures.

It is one mode with one name, **IFKP**. Nothing in it corrects errors:
noise prints as the odd wrong letter.

## What it is like

| | IFKP |
|---|---|
| Width | About 390 Hz |
| Speed | Three sending speeds. Normal is about as fast as steady typing. |
| Where it works | **At 1500 Hz** on the waterfall, unless you unlock it |
| Characters | Everything on the keyboard. **Lower case is quicker**: small letters take half the time of capitals. |
| AFC, REV | Not used. Neither does anything in IFKP. |

## Tuning

There is nothing to tune. IFKP stations meet at 1500 Hz on the waterfall,
and SimpleDigi holds IFKP there: with **Always receive and send at
1500 Hz** on (as it is to begin with), a click on the waterfall does not
move it.

So a station is tuned in with the **radio's dial**: turn it until the
signal sits between the yellow lines. Near enough is good enough: IFKP
reads the step from each tone to the next, not the tones themselves, so
an error of some tens of hertz, or a slow drift, does no harm.

To work a station elsewhere on the waterfall without touching the dial,
turn the setting off, and click the signal as in any other mode.

## A contact

An IFKP contact is typed like a PSK31 one: see
[Your first contact](first-contact.md).

- Give callsigns in the usual form, `k2xyz de kc2rgw`. SimpleDigi watches
  for `de` followed by a call, and lists that station as heard.
- Type in lower case. It goes out faster.
- When you stop typing, the transmitter stays on, idling. Press **RX**
  when you have finished, or end a macro with `<RX>`.

## Stations heard

Each call heard after a `de` is put in the **Messages** tab as an
`ifkp heard` row, with the time and how strong the signal was. See
[Messages and pictures](messages-pictures.md).

## Pictures

A picture sent during a contact is drawn in the **Picture** tab as it
arrives, in colour or grey, from 59 by 74 dots (the small "avatar" some
stations send with their call) up to 640 by 480. Press **Save as PNG…**
to keep it; the next picture replaces it.

The picture is sent as plain sound, with no protection, so it shows the
noise and fading of the path. A strong, steady signal gives a clean one.

To send one, see [Sending a picture](messages-pictures.md#sending-a-picture).

## Settings

On the **IFKP** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Sending speed** | Normal | **Half speed** when the other station loses letters to fading or noise. **Double speed** for a strong, steady signal. Your receiver reads all three without being told. |
| **Always receive and send at 1500 Hz** | On | Off lets you click a signal anywhere on the waterfall |

## The SQL slider

IFKP prints only while the signal meter is above the **SQL** slider,
**whether SQL is on or off**. If a signal you can see prints nothing, move
the slider left until the meter turns green on it. If noise prints
letters between transmissions, move it right.

## When it does not work

| What happens | Try this |
|---|---|
| Clicking the waterfall does nothing | That is the 1500 Hz lock. Tune with the radio's dial, or turn **Always receive and send at 1500 Hz** off. |
| A signal is there, and nothing prints | Move the **SQL** slider left. Check the signal sits between the yellow lines. |
| Letters missing or wrong | The signal is weak or fading: ask the station to send at half speed |
| The other station loses your text | Set **Sending speed** to **Half speed** |
| A station is not listed as heard | It did not send `de` and its call with spaces around them, or noise damaged the call |
| A picture is streaked or slanted | Noise, fading, or the two sound cards' clocks differ. With a sound card, see **Input clock correction** on the **Engine** page of [Settings](settings.md). |

More help: [Troubleshooting](troubleshooting.md).
