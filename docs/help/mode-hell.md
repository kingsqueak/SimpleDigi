# Hellschreiber

Hellschreiber, "Hell" for short, is the odd one out: it does not send
letters as codes. It sends a **picture** of each letter, column by column,
like a tiny fax, and the computer does not decode it at all. It draws
what arrives, and **you** read it.

That is its strength. Your eye picks letters out of noise that would
defeat a decoder, and a damaged letter is still half readable. It dates
from the 1920s and is still used, mostly as **Feld Hell**.

## Where the text appears

**Not in the Receive tab.** Hell text is drawn in the **Picture** tab, as
a paper strip that runs to the right and wraps into lines, like a page,
for as long as you receive (when the tab has room for one line only, the
strip slides to the left instead; make the window taller to see more). **Every line is drawn twice, one copy above
the other.** That is how every Hell printer works: nothing in the signal
says where a letter's top is, so one copy may show the letters cut in
half, bottom above top, and of the two copies one line of text is always
whole. Read whichever line is whole. The
**Picture** tab opens by itself when you choose a Hell mode, and the
Receive tab comes back when you leave it. Nothing is drawn while the
squelch is closed: turn **SQL** off, or lower it, for a weak signal.

- Nothing can be clicked, copied or logged from the strip: it is a
  picture. Type callsigns into the contact bar yourself.
- What you send is drawn on the strip too, so you see your own text among
  the other station's.
- **Save as PNG…** keeps the strip as a picture file.

## Which one

| Mode | Speed | Width | What it is |
|---|---|---|---|
| **FELDHELL** | About 25 words a minute | 245 Hz, more in practice | The standard. The signal is switched on and off, like fast Morse. |
| **SLOWHELL** | About 3 | 30 Hz | Feld Hell at an eighth of the speed, for very weak signals |
| **HELLX5**, **HELLX9** | About 125 and 225 | 1225 and 2205 Hz | Feld Hell five and nine times as fast. Wide: strong signals, and VHF. |
| **FSKH245** | About 25 | 125 Hz | Hell sent by shifting between two tones, not by on and off. Steady power, and better in static and fading. |
| **FSKH105** | About 25 | 55 Hz | The same, narrower |
| **HELL80** | About 50 | 300 Hz | A fast two-tone Hell |

Start with **FELDHELL**. Look for it around 14.063 MHz and 7.077 MHz.

## Tuning

- **Click the middle of the signal.** A Feld Hell signal is a grainy
  stripe; the two-tone modes look like a narrow RTTY signal.
- Tuning need not be exact. If you are a little off, the letters get
  fainter or smeared, and you can see it: nudge the tuning until they are
  crisp.
- **AFC does nothing in Hell.**
- In the two-tone modes (**FSKH245**, **FSKH105**, **HELL80**), if the
  letters come out as a negative, light on dark, press **REV**. In the
  others REV does nothing.

## Reading the strip

| What you see | What it means |
|---|---|
| Letters that lean, or drift up or down along the line | The two stations' timing differs slightly. Normal, and still readable. With a sound card, **Input clock correction** on the **Engine** page of [Settings](settings.md) straightens it. |
| Letters cut in half at the top and bottom edges, whole in the middle (or the other way round) | Normal: the two copies of the line. Read the whole one. |
| Grey speckles everywhere | Noise. The letters are the darker shapes that hold together. |
| A blank strip from a signal you can hear | The squelch is closed: turn **SQL** off or move its slider left |

With **SQL** on, the strip advances only while there is a signal, which
keeps it from filling with noise between transmissions.

## Sending

Type as usual. Capitals read best; many of the fonts draw small letters
as capitals anyway. A character with no shape in the font goes out as a
gap.

- **FELDHELL**, **SLOWHELL**, **HELLX5** and **HELLX9** are keyed on and
  off, like CW: gentle on the radio.
- The two-tone modes are **continuous full power**: run the radio at half
  its rating or less.
- A few dots go out before and after your text, so the other operator can
  see where it starts and ends.

## Settings

On the **Feld Hell** page of [Settings](settings.md).

| Setting | Usual | What it does, and when to change it |
|---|---|---|
| **Font for sent text** | Feld Hell (classic) | The shape of your letters. Try **Feld Fat** or **Feld Wide** when the other station struggles to read you. |
| **Width of sent letters** | 1 | 2 or 3 sends every column two or three times: fat letters that read through noise, at half or a third of the speed |
| **Send dots while idle** | Off | Turn on so the other station sees you are still there between sentences |
| **Dot edge shaping** | Medium | Keeps Feld Hell and Slow Hell narrow. **Soft** if you are told of clicks. Leave **Hard** alone. |
| **Received picture height** | 20 | How tall the letters are drawn. 14 is what is sent; 20 to 28 is smoother. |
| **Show received text light on dark** | Off | A matter of taste. Some find faint letters easier to see this way. |
| **Receive filter width** | 0 (Auto) | Auto suits each Hell mode. Set a narrower width, such as 150 Hz in Feld Hell, to cut noise and neighbours; the letters get softer. |
| **Signal level reading speed** | Medium | How fast the squelch closes after a station stops |

## When it does not work

| What happens | Try this |
|---|---|
| Nothing in the Receive tab | Look in the **Picture** tab |
| A blank or stalled strip | Turn **SQL** off |
| Letters too faint or broken | Tune more closely. Try **Show received text light on dark**. Ask for **Width of sent letters** 2. |
| Letters as a negative in a two-tone mode | **REV** |
| Smeared, soft letters | **Receive filter width** is set too narrow: put it back to 0 |
| Just a grainy mess at the right speed | Wrong Hell mode. Compare the width with the yellow lines. |

More help: [Troubleshooting](troubleshooting.md).
