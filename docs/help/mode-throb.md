# Throb

Throb is a slow, narrow mode for experiments at low power. It sends pairs
of tones as soft pulses, one, two or four a second, and it sounds like
its name. It reads signals well down in the noise for something so
simple, but it does not correct errors, and few stations use it: arrange
a contact first.

## Which one

| Mode | Speed | Width | |
|---|---|---|---|
| **THROB1** | About 10 words a minute | 65 Hz | The slowest; reads the weakest signals |
| **THROB2** | About 20 | 65 Hz | The usual choice |
| **THROB4** | About 40 | 130 Hz | For stronger signals |
| **THRBX1**, **THRBX2**, **THRBX4** | The same three speeds | 80 and 155 Hz | ThrobX: a later version with more signs. THRBX4 is not a standard mode: other programs may not have it. |

Throb and ThrobX do not read each other.

## Capitals, and few signs

Throb sends **capital letters and figures**. What you type in lower case
goes out in capitals, and a character the mode does not have goes out as
a space.

| | Signs it can send |
|---|---|
| Throb | `, . ' / ( )` |
| ThrobX | Those, and `# " + - ; : ? ! @ =` |

So in plain Throb, write `QRZ` without the question mark, and spell out
what you cannot type.

If you would sooner read lower case, turn on **Show received text in lower
case**, on the **All modes** page of [Settings](settings.md). It changes
only what you see. Throb has no settings of its own.

## Tuning

Throb is narrow and must be tuned closely.

- Use **Zoom**, and click the **middle** of the signal so it fills the
  space between the yellow lines.
- Leave **AFC** on: it pulls in the last hertz or two and follows slow
  drift.
- If a well-tuned signal prints rubbish, press **REV**.
- The signal's strength shows beside the AFC and SQL switches as `S/N`.

Both radios need to be steady. At one pulse a second, a drift of a few
hertz in a minute is enough to lose the signal.

## Receiving and sending

- Letters appear one at a time, slowly. At 10 words a minute a callsign
  takes several seconds.
- Keep transmissions short: a call, a report, a name.
- Turn **SQL** on to hide noise letters between transmissions.
- Use low power. That is what the mode is for.

## When it does not work

| What happens | Try this |
|---|---|
| Nothing prints, or rubbish | Tune more closely with **Zoom**. Then **REV**. Then the speed, and Throb against ThrobX. |
| Copy fades away after a minute | A radio is drifting. Check **AFC** is on, and let both radios warm up. |
| The tuning wanders off when nobody is sending | Noise is pulling the AFC: turn **SQL** on, or **AFC** off once tuned |
| Signs come out as spaces | The mode does not have them. See the table above. |

More help: [Troubleshooting](troubleshooting.md).
