# The DX cluster

A DX cluster is a worldwide noticeboard. An operator who hears an
interesting station types its call and frequency, a "spot", and everyone
connected sees it within seconds. SimpleDigi shows the spots for the
modes it works, and a click on one tunes your radio to it.

It needs an internet connection. **Cluster…**, in the top bar, opens the
window.

## Connecting

1. Leave **Cluster** as it is (`dxc.ve7cc.net`, port 23), or press **▾**
   beside it for a short list of clusters known to work.
2. Leave **Login** empty: your call from Settings is used. Leave
   **Password** empty unless the cluster asks for one.
3. Press **Connect**.

The dot turns green and the line beside it says "Connected to …". The
cluster's greeting scrolls by in the text at the bottom, and the latest
30 spots fill the list, unless you untick **Last 30 spots on connecting**.

The cluster stays connected when you close the window. If the connection
is lost, SimpleDigi tries again by itself: after 30 seconds, then at
longer intervals up to five minutes. Tick **Connect when SimpleDigi
starts** to have it connect every time.

## The list

| Column | What it shows |
|---|---|
| **UTC** | When the station was spotted |
| **kHz** | Its frequency |
| **Call** | The station |
| **Mode** | The mode named in the spot. With a question mark, as "PSK31?": none was named, and this is a guess from the frequency. |
| **Log** | **new**: not in your log at all. **new band**: in your log, but not on this band. |
| **Comment** | What the spotter wrote |
| **Country** | From the call |
| **Spotted by** | Who heard it. A spotter on your continent is a better sign than one far away. |

The newest spots are at the top. A spot stays for an hour, and a newer
spot of the same station replaces the older one. While the pointer is
over the list, new spots wait, so a row does not move as you click it.

## Which spots are shown

A busy cluster sends far more than you can use. Under **Show**:

| Choice | What you get |
|---|---|
| **Modes SimpleDigi works** | PSK, RTTY, Olivia, MFSK and the rest, and spots with no mode in the parts of the bands where those are found. FT8, CW and phone are left out. This is the one to use. |
| **All digital modes** | FT8, FT4, JS8 and others too, which SimpleDigi cannot decode |
| **Everything** | Every spot, CW and phone as well |

**This band only** keeps the list to the band your radio is on.

## Tuning to a spot

Click a spot. SimpleDigi:

- tunes the radio so the station is on your waterfall, and puts the
  decoder on it;
- changes to the spot's mode, when it names one SimpleDigi has;
- puts the call in the **Call** field and [looks it up](lookup.md).

Click the same spot again to tune to it again.

A spot is only as exact as the spotter's typing. Expect the signal within
a few hundred hertz of the yellow lines, and click it on the
[waterfall](tuning.md). If there is nothing, the station may have gone,
or the band may not be open from there to you.

The radio is not moved while you are transmitting.

## Sending a spot, and commands

The line at the bottom sends what you type to the cluster.

To spot a station you are hearing or working:

1. Put its call in the **Call** field of the main window.
2. Press **Spot the contact**. A line such as `dx 14070.5 K2ABC PSK31` is
   written for you.
3. Check it, then press **Send**.

> A spot goes to thousands of operators. Spot only what you hear
> yourself, check the call, and do not spot yourself: most clusters
> forbid it.

Commands differ from one kind of cluster to another. A few that most
understand:

| Command | What it does |
|---|---|
| `sh/dx 30` | Shows the latest 30 spots |
| `help` | The cluster's own help |
| `bye` | Leaves the cluster |

The text above the line shows the cluster's answers.

## Alerts

With **Alert for calls I watch for** ticked, a sound and a notice tell
you when a station on your watch list is spotted. The list is in the
[Alerts](alerts.md) window. Only spots that pass the **Show** choice
count.

## When something is not right

| What you see | What to do |
|---|---|
| "Could not connect to …" | Check the internet connection, then try another cluster from **▾**. Clusters come and go. |
| "Type your call as the login" | Your call is not set: type it in **Login**, or set "Your callsign" in [Settings](settings.md) |
| Connected, but the list stays empty | Choose **All digital modes** to see whether spots arrive at all. Few stations spot the keyboard modes on a quiet day. Untick **This band only**. |
| The cluster asks for a password and none is set | Most need none. Pick another cluster, or register with that one. |
| "No radio to tune: …" | A spot can only retune a radio SimpleDigi controls: see [Connecting your radio](connect-radio.md) |
| "Type the call in the Call box first" when you spot | **Spot the contact** spots the station in the contact row: fill in **Call** |
| "The frequency is not known" when you spot | Connect the radio, or type the frequency under **More ▾** |
| "Not while transmitting" | Wait until you are back on receive |
| Tuned, but nothing there | See "Tuning to a spot" above |
