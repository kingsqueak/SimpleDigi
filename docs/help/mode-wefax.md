# WEFAX

WEFAX is weather fax: weather charts, forecasts and satellite pictures
that meteorological services broadcast to ships on shortwave. SimpleDigi
draws them line by line as they arrive. A chart takes eight to twenty
minutes.

It is mostly for **receiving**, though you can also
[send a picture as a fax](#sending-a-fax). The broadcasts are free to listen to; all you
need is the station's frequency and timetable.

## Which one

| Mode | Use it for |
|---|---|
| **WEFAX576** | Nearly every weather fax broadcast. Start here. |
| **WEFAX288** | A few older or special services that send a coarser picture |

If the picture is squashed to half its width, or stretched to double, you
have the wrong one of the two.

## Finding a station

Weather fax stations keep fixed frequencies and a daily timetable. Some
that are heard widely:

| Station | Frequencies, kHz |
|---|---|
| Boston, USA (NMF) | 4235, 6340.5, 9110, 12750 |
| Point Reyes, USA (NMC) | 4346, 8682, 12786, 17151.2 |
| Hamburg, Germany (DDH, DDK) | 3855, 7880, 13882.5 |
| Northwood, UK (GYA) | 2618.5, 4610, 8040, 11086.5 |

Frequencies and times change. The full list is the "Worldwide Marine
Radiofacsimile Broadcast Schedules", published free by the US weather
service.

## Tuning

1. Put the radio on **USB**, with a filter of **2.4 kHz or wider**.
2. Set the dial **1.9 kHz below** the listed frequency. For Boston on
   9110 kHz, set **9108.1 kHz**.
3. Choose **WEFAX576**. The tuning mark goes to **1900 Hz** by itself.

The signal then sits around 1900 Hz, between the yellow lines: a band
about 800 Hz wide that looks like a scratchy smear while a chart is sent,
with a steady tone at the top for white paper. Leave **AFC** on; it trims
the last few hertz.

> Each time you choose a WEFAX mode it goes back to 1900 Hz. If you tune
> another way, change **Centre frequency** in the settings, not the
> tuning mark.

**SQL and REV do nothing in WEFAX.**

## Receiving a chart

You do nothing: reception is automatic. The **Picture** tab opens by
itself when you choose a fax mode; wait there.

1. The station sends a **start tone**, a rasping buzz, for a few seconds.
2. Then about half a minute of **phasing**: lines that are white with one
   black bar. SimpleDigi uses them to find the left edge.
3. Then the **chart**, top to bottom. The Picture tab shows it growing,
   marked **receiving**.
4. A **stop tone** ends it, and the picture is marked **complete**.

**Press Save as PNG… to keep it.** Nothing is saved for you, and the next
chart replaces the one on screen. Stations send charts one after another
with only a short gap: save each as it completes.

A chart that came in well is also noted in the **Messages** tab, as a
`wefax image` row. See [Messages and pictures](messages-pictures.md).

If you tune in after a chart has begun, SimpleDigi notices the picture
and starts drawing anyway, but it has missed the phasing: the chart's
edge is somewhere in the middle of the picture, and the rest wraps
round. The next chart will be straight.

## Reading the picture

| What you see | Cause | Cure |
|---|---|---|
| The picture leans to one side | Your sound card's clock is slightly off | Set **Input clock correction** on the **Engine** page of [Settings](settings.md). If only one station's charts lean, the fault is at its end. |
| The chart is split, its edge in the middle | Reception began without the phasing lines | Wait for the next chart |
| Lines torn into slanting stripes | Wrong **Lines per minute** | Nearly all stations use 120 |
| Speckles, like snow | Noise and static | A better antenna, another of the station's frequencies, or **Receive filter** on **Narrow** |
| Light and dark bands across it | Fading | Try another of the station's frequencies |
| Everything too dark or too light | Mistuned | Check the dial is 1.9 kHz below the listed frequency |
| A chart cut in two, or two joined in one | A stop tone was missed, or a fade looked like one | See **Picture detection threshold** below |

## Settings

On the **Weather fax** page of [Settings](settings.md). To begin with they
suit nearly every station.

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Lines per minute (IOC 576)** | 120 | The speed of WEFAX576 pictures. Must match the station. |
| **Lines per minute (IOC 288)** | 60 | The speed of WEFAX288 pictures. Check the station's timetable. |
| **Centre frequency** | 1900 Hz | Where the signal sits on the waterfall. Change it only if you set the dial differently. |
| **Black to white shift** | 800 Hz | Almost every station uses 800. A few use 850. |
| **Receive filter** | Narrow | **Narrow** for noisy signals; **Wide** gives sharper lines on a strong, clean one; **Medium** is between the two |
| **Longest picture (lines)** | 4000 | Ends a picture after this many lines if the stop tone is missed. Raise it if long charts are cut in two. |
| **Picture detection threshold** | 0.05 | Lower it (0.03) if charts end early in a fade. Raise it (0.07) if noise is drawn as a picture after a chart ends. |
| **Lines used for picture detection** | 15 | Raise it (25) for fewer false starts and stops; it then reacts more slowly |
| **Log each received fax** | Off | Adds a second row to the Messages tab for each chart, with the frequency and time |

## Sending a fax

You can send a picture as a fax: see
[Sending a picture](messages-pictures.md#sending-a-picture). It goes out
in grey at the **Lines per minute** set for the mode (120 for WEFAX576 and
60 for WEFAX288, unless you changed them), with the start tone, phasing
lines and stop tone a receiver expects.

## When it does not work

| What happens | Try this |
|---|---|
| Nothing is drawn | Check the timetable: stations pause between charts. Check the dial, USB, and that the signal sits between the yellow lines. |
| The signal is there, and still nothing | Wait for the next start tone. Check the radio's filter is 2.4 kHz or wider. |
| The Picture tab shows noise | A false start. It ends by itself; raise **Lines used for picture detection** if it happens often. |
| The chart I wanted is gone | The next one replaced it. Save each chart as soon as it is complete. |
| No `wefax image` row for a chart | The row is made only for charts that came in clearly. The picture is still in the Picture tab. |

More help: [Troubleshooting](troubleshooting.md).
