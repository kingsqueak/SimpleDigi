# The Events window

**Events**, at the top right of the main window, opens a list of what has
happened since SimpleDigi started, with the time of each:

- connecting to the engine, and losing it;
- the audio source opening, running, closing or failing;
- the radio connecting and going away;
- each transmission: its start, frequency and mode, and how it ended;
- recordings and text capture starting and stopping;
- RSIDs heard;
- every notice from the status line, including the ones that faded before
  you read them.

Problems (warnings and errors) are in red.

## Using it

| Control | What it does |
|---|---|
| **Problems only** | Shows only the red lines |
| **Copy** | Copies the lines shown, to paste into a message |
| **Save…** | Saves the lines shown to a text file |
| **Clear** | Empties the list |
| **Engine log file** | Opens the engine's own, more detailed log in your text editor. Shown only when this SimpleDigi started the engine. |

The list keeps the latest 2,000 lines, and starts empty each time
SimpleDigi starts.

## How a transmission ended

After each transmission a line says "Back to receive", and why:

| The reason | What it means |
|---|---|
| all sent | It ended normally, the text all sent |
| stopped | It was told to stop: **RX**, a macro's `<RX>`, or the end of a tune carrier |
| aborted | **ABORT** or **Escape** |
| the time limit was reached | It ran longer than **Longest transmission** (see [Settings](settings.md)) |
| the radio stopped taking audio or went away | The radio or the connection to it failed during the transmission |
| the radio did not take the dial it needed | With wideband IQ, the radio would not move its dial for the transmission |
| the signal would fall outside the radio's filter | Move the decoder towards the middle of the waterfall |
| transmit was locked | **Lock** was pressed while you were transmitting |
| the engine stopped | The engine closed during the transmission |
| the window that held transmit went away | The SimpleDigi window that unlocked transmit closed or lost the engine |
| it could not begin | Something stopped it before it started; the line before it usually says what |

The reasons that point to a problem are in red.

A red line "The connection to the radio was lost while it was keyed" means
SimpleDigi could not tell the radio to stop. **Look at the radio at once**,
and switch it back to receive by hand if it is still transmitting.

## Reporting a problem

When something goes wrong, the Events window is the first thing to look at
and the first thing to send:

1. Tick **Problems only** to see what went wrong, and when.
2. Untick it, and **Save…** the whole list.
3. If SimpleDigi started the engine, open the **Engine log file** and save
   a copy of it too.
4. Say what you were doing and at what time, and add both files. A
   [recording](recording.md) of a signal that would not decode helps as
   well.

