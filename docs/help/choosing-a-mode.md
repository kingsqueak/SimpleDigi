# Choosing a mode

SimpleDigi has more than a hundred and fifty modes, in about twenty
families. You need very few of them. This topic says which to pick for
what you want to do, and what the numbers in a mode's name mean.

> To answer a station, use the mode it is sending. This topic is for when
> the choice is yours: calling CQ, arranging a contact, or running a net.

## The short answer

| You want to | Pick | Why |
|---|---|---|
| Chat by keyboard, and find someone to chat with | **BPSK31** | The most used keyboard mode. Narrow, easy to tune, works at low power. See [PSK](mode-psk.md). |
| Chat when signals are weak or fading | **OLIVIA-8/250**, **THOR16** or **MFSK16** | They correct errors, and print clean text from a signal you can hardly hear. Slower than PSK. |
| Work a contest, or many stations fast | **RTTY** | What the RTTY contests use. Short exchanges, quick turns. See [RTTY](mode-rtty.md). |
| Work Morse stations | **CW** | SimpleDigi reads and sends Morse for you. See [CW](mode-cw.md). |
| Keyboard contacts with strong error correction | **JTTY** | The new mode from WSJT-X: clean text or none at all, down into the noise. See [JTTY](mode-jtty.md). |
| Run a net, or pass messages and forms | **MT63-1KL** or **MT63-2KL** | Fast, corrects errors, survives being sent through an FM voice radio. See [NBEMS](nbems.md). |
| Send files fast on a good path | A PSK-R mode such as **PSK250R** or **PSK500R** | Fast with error correction. See [PSK](mode-psk.md). |
| Chat on a low band at night, with a drifting radio | **DOMEX8** or **THOR8** | They forgive poor tuning and drift |
| Leave the station listening and be called by callsign | **FSQ** | Made for it: stations call each other by callsign. See [FSQ](mode-fsq.md). |
| Receive weather charts | **WEFAX576** | Weather services broadcast them. You can also send a picture as a fax. See [WEFAX](mode-wefax.md). |
| Receive maritime safety bulletins | **NAVTEX** | Receive. See [Navtex and SITOR-B](mode-navtex.md). |

If you do not know which to start with: **BPSK31**. The
[first contact](first-contact.md) topic walks through one.

## What you trade

Every mode is a bargain between three things. No mode is best at all of
them.

| | What it means | Modes that do it best |
|---|---|---|
| **Speed** | How fast text goes | The fast PSK modes, MT63, RTTY |
| **Getting through** | Reading a weak or fading signal without errors | Olivia, Thor, MFSK, JTTY |
| **Width** | How much of the band it takes | BPSK31 (31 Hz), CW, JTTY (125 Hz) |

Two rules of thumb follow:

- **Slower and wider gets through better.** OLIVIA-8/250 prints in noise
  that leaves BPSK31 printing rubbish, but at a third of the speed and
  eight times the width.
- **Use the narrowest mode that does the job.** A 2000 Hz mode takes the
  room of dozens of BPSK31 contacts.

## Reading a mode's name

| Name | How to read it |
|---|---|
| **BPSK31**, **BPSK63**, **BPSK125** | The number is the speed, and also roughly the width in hertz. Doubling it doubles both. |
| **QPSK31**, **8PSK250** | Q and 8: more information on the same signal. See [PSK](mode-psk.md). |
| **PSK125R**, **BPSK63F**, **8PSK250F** | R and F: with error correction |
| **PSK250RC6** | C6: six signals side by side, six times the speed and more than six times the width |
| **OLIVIA-8/250**, **Cont-4/500** | Tones / width in hertz. More tones is slower and gets through better. |
| **MFSK16**, **THOR16**, **DOMX16** | The speed. Lower numbers are slower and get through better. |
| **MT63-1KL** | The width (500, 1000 or 2000 Hz), then L or S: long or short protection against fading |
| **RTTY**, **CW**, **JTTY**, **FSQ**, **IFKP** | One mode each. Their options are in [Settings](settings.md). |

## The families

Every family has its own topic.

| Family | Good for | Topic |
|---|---|---|
| PSK | Everyday keyboard chat; fast file transfer with the R modes | [PSK](mode-psk.md) |
| RTTY | Contests, DX, and tradition | [RTTY](mode-rtty.md) |
| CW | Morse code | [CW](mode-cw.md) |
| JTTY | Keyboard contacts that print without errors | [JTTY](mode-jtty.md) |
| MFSK | Weak-signal chat, pictures | [MFSK](mode-mfsk.md) |
| Olivia | The weakest signals | [Olivia](mode-olivia.md) |
| Contestia | Like Olivia, twice as fast, capitals only | [Contestia](mode-contestia.md) |
| MT63 | Nets and message handling | [MT63](mode-mt63.md) |
| Thor | Weak signals with drift, pictures | [Thor](mode-thor.md) |
| DominoEX | Low bands, poor tuning, drift | [DominoEX](mode-dominoex.md) |
| Throb | Slow experiments at very low power | [Throb](mode-throb.md) |
| Hellschreiber | Text sent as a picture, read by eye | [Hellschreiber](mode-hell.md) |
| FSQ | Chat and nets by callsign | [FSQ](mode-fsq.md) |
| IFKP | Chat with pictures, easy tuning | [IFKP](mode-ifkp.md) |
| SCAMP | Very simple low-power radios | [SCAMP](mode-scamp.md) |
| Navtex and SITOR-B | Receiving maritime broadcasts | [Navtex and SITOR-B](mode-navtex.md) |
| WEFAX | Receiving weather charts | [WEFAX](mode-wefax.md) |

## Making sure the other station can follow

- **Stay where the mode is used.** Each mode has its usual part of each
  band; your band plan lists them. A mode sent where nobody expects it
  goes unanswered.
- **Send an RSID** when you use anything but BPSK31, RTTY or CW: it tells
  the other station's program which mode you are in, and tunes it. Turn on
  **Send RSID at the start of each transmission**, on the **All modes**
  page of [Settings](settings.md). See [Signals heard](signals-heard.md).
- **Check the width against your radio's filter.** A 2000 Hz mode does not
  fit a 2400 Hz filter unless it sits in the middle of it. The two yellow
  lines on the waterfall show the width.
- **Check your licence** before using the widest and fastest modes on the
  HF bands: some countries limit a signal's width there.

## When you do not know what a station is sending

You do not have to choose: SimpleDigi can name it. Turn on **SigID**, or
see [Reading the waterfall](waterfall-basics.md) to tell the common modes
by eye.
