# Alerts

An alert tells you when something you are waiting for turns up, so you
can leave SimpleDigi running on a frequency and do something else. An
alert:

- plays a sound;
- shows a notice with a bell in the status line, such as "🔔 Your call
  K2ABC in the received text";
- highlights what it found in the received text, on a dark yellow
  background.

**Alerts…**, beside the received text, opens the window. Changes take
effect at once.

## What you can be told about

| Tick or fill in | You are told when |
|---|---|
| **My call is in the received text** | Someone sends your call: an answer to your CQ, or a station calling you. On to begin with. |
| **A station not in my log calls CQ** | A station you have never worked calls CQ |
| **One of these stations is heard** | A station on your list sends its call. Type the calls with commas or spaces between: `K1ABC, DL1XYZ`. |
| **These words or patterns are in the received text** | One of your words appears. One to a line. |

**Play the system's alert sound** turns the sound on or off. The notice
and the highlight come either way.

## Watching for stations

For a friend you have a schedule with, a net control station, or a
country you need, type the calls in **One of these stations is heard**.

The station is found when it sends its own call after DE, CQ or QRZ, as
in `CQ CQ de K1ABC`. It is still found when it signs portable: K1ABC/P
and PA/K1ABC both count as K1ABC.

The same list is used by the [DX cluster](cluster.md): with the cluster
connected, you are told when one of these stations is spotted, on any
band, and a click on the spot takes you there.

## Watching for words

Each line of **These words or patterns** is looked for in the received
text, capitals or not. Some that are useful:

| Line | Finds |
|---|---|
| `SKED` | A station asking for a schedule |
| `QRV` | A station saying it is ready |
| `POTA` | Parks on the Air activators |
| `\bDX\b` | DX as a word by itself, not inside another word such as DXCC |

A plain word is found anywhere, even inside a longer word: `DX` alone
would also find DXCC and K1DX. Put `\b` at each end to match a whole word
only.

For those who know them, a line may be any regular expression. A line
that is not a valid one is matched as plain text, and a red line in the
window says so.

To stop watching for something, delete it from its box.

## Things to know

- An alert is not repeated within **two minutes**, so a station that
  sends your call five times in one over sounds once.
- Alerts watch the main decoder: the text in the **Receive** tab. The
  [signal browser](signals-heard.md) is not watched.
- Your call is the one in [Settings](settings.md), "Your callsign". With
  none set, the first alert cannot work.
- Every alert is also kept, with its time, in
  [the Events window](events.md). After an hour away, look there for
  what you missed.

## When something is not right

| What you see | What to do |
|---|---|
| The notice comes but no sound | Tick **Play the system's alert sound**, and check the computer's own alert volume. On Linux the sound needs `canberra-gtk-play` or `paplay`. |
| No alert for my call | Set your call in Settings. The call must be decoded whole: a damaged letter spoils it. |
| No alert for a watched station | It must send its call after DE, CQ or QRZ. A call in the middle of other text is not counted; add it as a word instead. |
| Far too many alerts | A word is too short and matches inside others. Put `\b` at each end. |
| "Not a pattern, matched as plain text" | The line has characters such as `(` or `[` that mean something in a pattern. It still works as plain text. |
