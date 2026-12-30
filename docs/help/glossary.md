# Words used in this help

Short meanings of the radio and program words used in this help and on
SimpleDigi's buttons. The search box above the list of topics finds a word
here as well as anywhere else.

## On the air

| Word | What it means |
|---|---|
| Call, callsign | The name a station is licensed under, such as K1ABC. Yours is set in [Settings](settings.md). |
| Contact, QSO | An exchange between two stations. Each one is a line in [the log](log.md). |
| CQ | A call to any station: "CQ CQ de K1ABC" means K1ABC will answer whoever replies |
| de | "From", before the sender's call: "W9XYZ de K1ABC" is K1ABC calling W9XYZ |
| DX | A station far away, usually in another country or continent |
| K, KN, SK | Ends of an over. K: go ahead, anyone. KN: go ahead, only the station I am working. SK: this was my last over. |
| Over | One turn at sending. Stations take turns: you send, then you listen. |
| QTH | Where a station is: its town or place |
| Locator, grid square | A short code for a place on the map, such as FN42 or FN42ab (Maidenhead locator). Used to work out distance and bearing. |
| RST, report | How well you receive a station, as three figures: 599 is perfect, and the usual report in digital modes |
| 73 | "Best wishes", said at the end of a contact |
| UTC | The one clock all radio logs use, the same everywhere. The log's times are in UTC. |
| Band | A range of frequencies set aside for amateur radio, named by wavelength: the 20 metre band is around 14 MHz |

## Signals and modes

| Word | What it means |
|---|---|
| Mode | The way text is turned into sound: PSK31, RTTY, Olivia and the rest. Both stations must use the same one. See [Choosing a mode](choosing-a-mode.md). |
| Modem | The part of the program that sends and decodes one mode |
| Decoder | The receiving half of the modem. "The decoder's frequency" is where it is listening: between the yellow lines on the waterfall. |
| Carrier, audio frequency | Where in the audio your signal sits, in hertz: 1500 Hz is the middle of what most radios pass. The **Carrier** box shows it. |
| Bandwidth, width | How much room a signal takes, in hertz. BPSK31 takes about 31 Hz, Olivia 8/500 takes 500. Narrow signals leave room for others; wide ones often get through better. |
| Baud | Symbols sent in a second. The number in many mode names: PSK31 sends about 31 a second. More is faster and needs a better signal. |
| Tone | One steady note. Many modes send by hopping between tones: RTTY uses two, MFSK16 sixteen. |
| Mark and space | The two tones of RTTY |
| Shift | How far apart those two tones are: 170 Hz in amateur RTTY |
| FEC, error correction | Extra information sent with the text so the receiver can repair mistakes. It makes a mode slower and much sturdier. |
| Interleave | Spreading each letter over a longer time, so that a short burst of noise damages many letters a little and none beyond repair |
| S/N, signal to noise | How far a signal stands above the noise, in dB. Larger is better; below 0 the signal is weaker than the noise, and some modes still read it. |
| IMD | A PSK report of how clean a signal is, in dB below the signal. -24 or better (a larger number after the minus) is clean. See [PSK](mode-psk.md). |
| dB, decibel | A way to compare two strengths. 3 dB is twice the power, 10 dB ten times. |
| dBFS | A level counted down from the most a computer can represent, which is 0. The receive meter reads in it: -20 dBFS is comfortable, 0 is clipping. |
| Clipping | Audio too loud to be represented, so its peaks are cut off. It spoils decoding on receive and makes a wide signal on transmit. |
| Drift | A signal that slowly changes frequency as a radio warms up. **AFC** follows it. |
| Fading | A signal that grows and shrinks as the path between the stations changes. Normal on the short-wave bands. |
| Idle | What a mode sends when you are transmitting and not typing |
| Sideband, USB, LSB | The two ways a voice radio can place audio on the air. Digital modes use **USB** (upper sideband) on every band. |

## The radio and the computer

| Word | What it means |
|---|---|
| ALC | The radio's own protection against too much audio. Its meter should barely move in digital modes. See [levels](levels.md). |
| CAT | The radio's control connection to a computer, over which a program reads and sets its frequency |
| Dial, VFO | The frequency the radio is tuned to. A signal's own frequency is the dial plus its audio frequency (on USB). |
| Drive | How hard the transmitter is being pushed: here, the transmit audio level |
| Dummy load | A resistor that takes the transmitter's power in place of an antenna, for testing without sending anything on the air |
| Filter, passband | The slice of the band the radio lets through, about 3 kHz wide for sideband. Signals outside it are not received, and yours would not be sent. |
| IQ | A wider stream some radio programs can send: SimpleDigi then sees 9 kHz of the band at once and tunes inside it. See [Wideband IQ input](iq-input.md). |
| PTT | "Push to talk": switching the radio from receive to transmit |
| rigctld | A small free program (part of Hamlib) that lets other programs read and set a radio's frequency and key it. Used with a sound card. |
| flrig | A free transceiver control program; SimpleDigi can read and set the radio's frequency and key it through flrig's XML-RPC server with a sound card. See [Using a sound card](sound-card.md). |
| RX, TX | Receive, transmit |
| Sound card | Any audio device the computer knows: often one built into the radio and reached over its USB socket. See [Using a sound card](sound-card.md). |
| TCI | A network connection some radio programs offer (SimpleHPSDR, ExpertSDR3 and others). It carries the audio both ways, the frequency and the keying over one link. See [Connecting your radio over TCI](connect-radio.md). |
| Tune | A steady tone for setting levels or adjusting an antenna tuner. The **Tune** button sends one. |
| VOX | The radio switching to transmit by itself when it hears audio |
| WAV | A sound file. SimpleDigi records to one and can decode from one. See [Recording and playing audio](recording.md). |

## In SimpleDigi

| Word | What it means |
|---|---|
| AFC | Automatic frequency control: the decoder follows a signal that drifts. See [Tuning in a signal](tuning.md#afc-follow-the-signal). |
| HOLD TX | Keeps your transmit frequency still while AFC or a click moves the receiver. See [Tuning in a signal](tuning.md#hold-tx-stay-on-your-own-frequency). |
| QSY | In sound card mode with CAT connected, shifts the radio's dial to move the tuned signal to your sweet spot (right-click to return). See [Tuning in a signal](tuning.md#qsy-move-a-signal-to-the-sweet-spot-sound-card). |
| Sweet spot | The audio frequency that the sound-card **QSY** button and `<GOHOME>` move a signal to (1500 Hz by default). See [Settings](settings.md). |
| Capture | Adding everything received to a text file as it arrives. See [Received text](receive.md). |
| Engine | The part of SimpleDigi that decodes, sends and talks to the radio. The window you see starts it and shows what it does. See [What SimpleDigi is](welcome.md#the-two-parts-of-the-program). |
| Follow | Moving the decoder by itself to each new signal SigID names. See [Signals heard](signals-heard.md#follow). |
| Heard | The list of signals named by RSID and SigID, at the right of the main window, with the text read from them |
| Lock, Unlock TX | Transmit is locked when SimpleDigi starts, so nothing keys the radio by accident. See [Transmitting](transmit.md#transmit-starts-locked). |
| Macro | A button that sends text you have prepared: a CQ call, your name and place. See [Macros](macros.md). |
| Monitor only | A window that can watch what the engine does, but not change anything or transmit |
| NB, noise blanker | Takes clicks and crackle out of an IQ stream before it is decoded. See [Wideband IQ input](iq-input.md#noise-blanker). |
| Phase (PSK) | How cleanly a PSK signal arrives, in per cent. Higher is better. See [PSK](mode-psk.md). |
| Tag | A word in angle brackets inside a macro, such as `<MYCALL>`, that is filled in or carried out when the macro runs. See [Macro tags](macro-tags.md). |
| REV | Reverse: swaps the high and low tones, for a station that is upside down. See [Tuning in a signal](tuning.md#rev-reverse). |
| RSID | A short burst at the start of a transmission that names its mode, so the other station's program can switch to it. See [Signals heard](signals-heard.md#rsid). |
| SigID | SimpleDigi naming the mode of a signal by its look, with no help from the sender. See [Signals heard](signals-heard.md#sigid). |
| Signal browser | The list that reads every PSK, RTTY, CW or JTTY signal on the waterfall at once, each on its own line |
| SQL, squelch | Printing only while a signal is there, so noise does not print as random letters. See [Tuning in a signal](tuning.md#sql-squelch). |
| Waterfall | The moving picture of the band: frequency from left to right, time running down, brightness for strength. See [Reading the waterfall](waterfall-basics.md). |
| Yellow lines | Two things have this name. On the waterfall, the pair of lines that mark where the decoder is. Under the top bar, a line of text that warns of a problem. |

## Logging, contests and online

| Word | What it means |
|---|---|
| ADIF | The file format every logging program reads. SimpleDigi's log is an ADIF file. |
| Cabrillo | The file format contest organisers take entries in. See [Contests](contest.md#the-cabrillo-file). |
| Cluster, DX cluster | A network where operators tell each other which stations are on, and where. See [The DX cluster](cluster.md). |
| Spot | One such report: a call, a frequency and a few words |
| Dupe | A station you have already worked in this contest, where a second contact does not count |
| Exchange | What a contest asks each station to send: often a report and a serial number or a zone |
| Serial number | A number that goes up by one with each contest contact: 001, 002, 003 |
| eQSL | A web service for exchanging electronic confirmation cards (QSL cards) |
| QSL | A confirmation of a contact, once a postcard and now mostly electronic |
| QRZ, HamQTH | Web sites that tell you who holds a call: name, place, locator. See [Looking up a call](lookup.md). |
| PSK Reporter | A web map of who hears whom in the digital modes. See [Online logs and PSK Reporter](online.md#psk-reporter). |
| NBEMS | A set of programs (flmsg, flamp, flarq) for passing messages and files by radio. See [NBEMS](nbems.md). |
| UDP | A simple way for two programs to pass messages over a network. SimpleDigi uses it to hand each logged contact to another logging program. |

Something not here? Try the search box, or [Troubleshooting](troubleshooting.md).
