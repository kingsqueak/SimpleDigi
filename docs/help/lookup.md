# Looking up a call

When a call is in the **Call** field, SimpleDigi can tell you three things
about it:

- from its own country file: the country, the zones, and roughly how far
  away and in which direction it is;
- from your log: whether you have worked it before (see [The log](log.md));
- from QRZ.com or HamQTH.com, if you set one up: the operator's name, town
  and locator, put into the contact's fields for you.

The first two need no setting up and no internet.

## The line under the contact row

As soon as a call is typed or picked, a line appears under the fields:

```
Germany · EU · CQ 14 · ITU 28  ·  about 6100 km at 48° (middle of the country)  ·  not in the log
```

| Part | What it means |
|---|---|
| Germany · EU | The country and the continent of the call |
| CQ 14 · ITU 28 | Its CQ and ITU zones, which some contests and awards ask for |
| about 6100 km at 48° | The distance, and the direction to point a beam, from your locator |
| (middle of the country) | Their locator is not known yet, so the distance is to the middle of their country. For a large country this can be far out. |
| not in the log | Whether you have worked the station |

Once the **Loc** field holds their locator, the distance and bearing are
worked out from it, and "about" goes away.

Distances are in kilometres. They need your own locator: set **My
locator** in the Log window (**Log…**).

The country comes from the call's prefix, using the country file built
into SimpleDigi. Press **Update** in the Log window now and then to fetch
the newest one. A call signing /MM (at sea) or /AM (in the air) has no
country.

## Looking a call up online

A lookup service knows what the country file cannot: who the operator is
and where exactly.

| Service | What you need | What you get |
|---|---|---|
| **QRZ.com** | A QRZ account. A paid "XML" subscription gives the whole record; a free account gives only part of it, often just the name. | Name, town, state, county, locator |
| **HamQTH.com** | A free HamQTH account | Name, town, locator |

To set one up:

1. Press **Log…**, then **Online…** in the Log window.
2. Under **Look up calls**, set **Look up with** to **QRZ.com** or
   **HamQTH.com**.
3. Type your **User** name and **Password** for that service in its
   section below.
4. Press **Test the lookup**. It looks up your own call and says whether
   it worked.
5. Press **Save**.

Passwords are kept in your system's keychain, not in a settings file.

## Using it

With **Look up a call as soon as it is picked from the received text**
ticked (it is, to begin with), a lookup runs by itself whenever you click
or double-click a call in the received text, or tune to a
[cluster](cluster.md) spot. For a call you typed, press **Look up**.

A second line then appears under the fields:

```
QRZ: DL1ABC: Hans Muster · Hamburg · Germany · JO43xn
```

and the **Name**, **QTH**, **Loc**, **State** and **County** fields are
filled.

> A lookup fills only fields that are **empty**. What you typed, or picked
> from the received text, is never replaced. If the operator at the key
> says his name is Bob, and the record says Robert, what you entered stays.

**QRZ ↗** is separate and needs no setting up: it opens the call's page on
QRZ.com in your web browser.

## When it does not work

The reason is shown on the lookup line under the fields.

| What you see | What to do |
|---|---|
| "Choose a lookup (QRZ or HamQTH) in the Log window, Online…" | **Look up with** is set to **Nothing** |
| "Set the QRZ user name and password first" | Type them in the Online window, and **Save** |
| "QRZ login: …" or "the login was not accepted" | The user name or password is wrong. Try them on the service's web site. |
| "QRZ does not know K2ABC" | The call is not in its records: a new or mistyped call, or a special event station |
| Only the name is filled, with a note about a subscription | A free QRZ account. Subscribe on QRZ.com, or use HamQTH. |
| "Cannot reach QRZ" or "did not answer in time" | No internet, or the service is down. The country line still works. |
| No distance or bearing | **My locator** is not set, in the Log window |
| The country is wrong | **Update** the country file in the Log window |
