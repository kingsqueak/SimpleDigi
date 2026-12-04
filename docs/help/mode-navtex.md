# Navtex and SITOR-B

Navtex is the worldwide service that broadcasts safety information to
ships: navigational warnings, gale warnings, weather forecasts, search
and rescue notices. Coast stations send it on fixed frequencies at fixed
times, and anyone with a receiver and a good antenna can read it.

**SITOR-B** is the signal Navtex is made of, without the bulletin
format. Use it for other maritime text broadcasts on shortwave, such as
weather and news for ships.

Both are for **listening**. These frequencies belong to the maritime
service: do not transmit there.

## Which one

| Mode | Use it for | What you get |
|---|---|---|
| **NAVTEX** | Navtex broadcasts | The text as it arrives in the **Receive** tab, and each bulletin whole in the **Messages** tab |
| **SITORB** | Any other SITOR-B broadcast | The text in the **Receive** tab only |

## Where and when

| Frequency | What is sent |
|---|---|
| **518 kHz** | The international service, in English |
| **490 kHz** | National services, in the local language |
| **4209.5 kHz** | Navtex on shortwave, mostly in tropical waters |

Each coast station has a letter and a ten-minute slot every four hours,
so nothing is on the air most of the time, and then a station you did not
expect appears. Reception is best at night, when 518 kHz carries for
hundreds of miles. Timetables are published by the maritime
authorities; search for "Navtex schedule" and your sea area.

## Tuning

A Navtex signal is like [RTTY](mode-rtty.md): two tones 170 Hz apart,
with a busier sound. The yellow lines are 170 Hz apart to match.

1. Put the radio on **USB**, with its filter at 500 Hz or wider.
2. Set the dial **below** the listed frequency by the height on the
   waterfall where you want the signal. For 518 kHz to appear at 1000 Hz,
   set the dial to **517.000 kHz**; for 1500 Hz, 516.500 kHz.
3. When a station comes on, click **between its two lines**.
4. Leave **AFC** on. It moves the decoder onto the signal and holds it
   there.

If text is rubbish from a signal that is well tuned, press **REV**.

**SQL does nothing here.** The decoder decides by itself what is a signal.
Its state shows in the status line at the bottom of the window, and the
signal's strength beside the AFC and SQL switches.

## Reading a bulletin

Every character is sent **twice**, a moment apart. When one copy is
damaged, the other is used. So Navtex reads well on a noisy band, but it
cannot repair a deep fade: damaged text prints as wrong characters.

A bulletin looks like this:

```
ZCZC OA42
151230 UTC MAR
NAVAREA ONE 087
ENGLISH CHANNEL. LIGHT BUOY UNLIT.
NNNN
```

| Part | Meaning |
|---|---|
| `ZCZC` | A bulletin starts |
| First letter (`O`) | The coast station |
| Second letter (`A`) | The subject. See below. |
| Two figures (`42`) | The bulletin's number. `00` is urgent. |
| `NNNN` | The bulletin ends |

| Subject letter | It is |
|---|---|
| A | Navigational warning |
| B | Gale or storm warning |
| C | Ice report |
| D | Search and rescue, piracy |
| E | Weather forecast |
| L | More navigational warnings |

Other letters are used for pilot services, navigation systems and the
like.

## The Messages tab

In **NAVTEX**, each bulletin is also put in the **Messages** tab as one
`navtex bulletin` row, when its end arrives. The small print gives the
station letter, the subject in words and the number. See
[Messages and pictures](messages-pictures.md).

| In the small print | Meaning |
|---|---|
| `lostHeader=1` | You tuned in, or the signal came up, after the bulletin had started. The beginning is missing. |
| `lostTrailer=1` | The end was not heard before the next bulletin began |
| `timedOut=1` | Ten minutes passed without an end: the signal was lost |

Stations repeat their bulletins at every slot until they expire, and
SimpleDigi lists each one every time it is heard. The list keeps the
latest 500 rows, and is emptied when SimpleDigi closes: copy out what you
need.

## Settings

One is on the **NAVTEX and SITOR-B** page of [Settings](settings.md), the
other on **All modes**.

| Setting | Page | Usual | What it does, and when to change it |
|---|---|---|---|
| **Shortest message to keep** | NAVTEX and SITOR-B | 0 | Bulletins shorter than this many characters are left out of the Messages tab. Set 20 or so to drop the scraps that noise produces. |
| **Use international (ITA2) punctuation** | All modes | Off | Turn **on** for Navtex: it is the table coast stations use. Only a few signs differ. It also applies to RTTY, so turn it off again for amateur RTTY. |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing on the waterfall | No station is in its slot, or it is daytime, or the antenna is too small for 518 kHz. Listen after dark. |
| A signal, and rubbish | **REV**. Check the radio is on USB. |
| Text prints, and nothing appears in Messages | You are in **SITORB**, or the bulletin has not ended yet, or its start and end were both lost |
| Wrong signs: `$`, `"`, `;` | Turn on **Use international (ITA2) punctuation** |
| Many wrong letters | The signal is weak. A narrower filter on the radio (500 Hz) helps. |
| The decoder slides off to another signal | Turn **AFC** off once you are tuned |

More help: [Troubleshooting](troubleshooting.md).
