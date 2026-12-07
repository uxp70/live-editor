# Playtest: Live Editor

A 10-minute script for the one thing this mod has never done: run inside
Geometry Dash. The README's *Known limitations* still says **"Built and linked,
but not yet played"** — this document is how that line gets removed.

Nothing in here has been run yet. The first person to follow it is the first
test, not a re-check of an earlier one.

---

## What you need

| | |
| --- | --- |
| **Two players** | two game windows on one PC (both `127.0.0.1`), or a PC plus an Android phone on the same Wi-Fi |
| **One relay** | one copy of the `dist/` folder, started once, used by both players |
| **Same level** | both open the **same** custom level file in the editor, or a scratch level each (phase 9 explains why this matters) |
| **Versions** | Geode 6.1.0+, Geometry Dash 2.2091, the same mod version on both sides |

Fill this in before you start, so a failure can be reported without guesswork:

```
Mod version (Server setup footer):  v______   (both sides must match)
Platform:                           Windows / Android64 / other: ______
Geode / GD version:                 ______ / ______
Screens:                            PC ______ x ______ , phone ______
Relay address used:                 ______        direct  /  via tunnel
```

**Where the log is.** Geode's own log is the record of what the mod did. Keep
Geode's log window open on the host machine for the whole run (Geode's menu, or
the log file Geode writes on your platform). Every mod line starts with
`Live Editor`. If a phase fails, copy those lines while they are still on
screen — they are the only thing that shows *why*.

**Two windows on one PC.** Both windows use `127.0.0.1:3004`. A window that
uses `127.0.0.1` while the other uses the LAN address is a separate machine to
the relay, and some checks below will look like failures when they are not.

---

## Phase 1 — Start the relay (about 1 minute)

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 1.1 | Double-click **Start Relay (Windows).bat** / **Start Relay (Mac).command** / run `sh "Start Relay (Linux).sh"` in the `dist/` folder | Your browser opens the **relay panel**. No terminal window stays open on Windows/macOS | A terminal flashes and closes; no panel opens; the panel opens but says the relay is not running |
| 1.2 | Read the **Address for your friends** card | One address, in large text, e.g. `192.168.1.20:3004`, with **Copy address** | The address shows `127.0.0.1` on a machine other players must reach over the network |
| 1.3 | Look at **Relay details** | The mod version this relay serves is the version you are about to test | A different version — the relay is serving a stale `updates.json` or package |
| 1.4 | Leave the relay running, close the panel tab, then open `http://127.0.0.1:3004/` again | The panel comes back and still shows the relay running | The relay stopped when the tab closed |

Record the address from 1.2 — both players use it in phase 2.

---

## Phase 2 — Connect and join (about 2 minutes)

Do this in **window A** (the host) and then **window B**.

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 2.1 | Open any custom level in the **editor**. Find the **LIVE** chip | The chip is on screen with the line **play together** under it | No chip anywhere; the chip only appears after entering build mode |
| 2.2 | **LIVE** → **Server setup** → **Paste** (with the address on the clipboard) | The address appears in the field, a test runs by itself, and the panel reads green **Relay reached**. The footer shows your version and an update state | The clipboard is reported empty; *Could not reach the relay*; the footer is blank |
| 2.3 | Window A: **LIVE** → **Host a session** → optionally a room name and password → **Create session** | A 5-character code appears and is copied to your clipboard | No code; a code containing `0`, `1`, `O` or `I` |
| 2.4 | Window B: **LIVE** → **Browse rooms** | The host's room is listed with its name and player count, marked private if it has a password | An empty list while both use the same address; the count is wrong |
| 2.5 | Window B: press **Join** (enter the password if asked) | You join; the joiner's window **closes by itself** once the level has been shared, and the line under **LIVE** shows the code and player count | The window stays open; it closes but the editor never appears; *Wrong password* for the right password |
| 2.6 | Also test the other way: reopen **LIVE** on B and type the code in **CODE FROM HOST** → **Join** | The same result as 2.5 | Typing a valid code does nothing |

**Replace mine (only if you deliberately opened a different level on B).** A
prompt offers **Leave** or **Replace mine**. **Replace mine** copies the host's
objects *and* erases B's objects — use a level you do not need. If you did open
the same level on both sides, no prompt should appear.

---

## Phase 3 — The LIVE chip must stay out of the editor's way (about 1 minute)

This is the check that the chip exists for. It must never cover Geometry Dash's
own buttons, and it must never leave the screen.

For **each** editor mode in the left column, look at the chip's position:

| # | Mode | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 3.1 | **Build** | The chip sits in free space, clear of the top bar, the bottom toolbar, the object tabs and the right-hand button column | The chip sits on **EDIT OBJ**, **COLOR**, **HSV**, **GO TO LAYER** or **DE-SELECT**; the chip overlaps the tab column |
| 3.2 | **Edit** | The chip is still clear of every button after the right-hand column changes | It moves *onto* the new column, or its status line is cut off by a button |
| 3.3 | **Delete** | Same | Same |
| 3.4 | **View** | Same | Same |
| 3.5 | Switch build → edit → delete → view a few times | The chip moves only when it has to, and never ends up half off the edge of the screen | The chip flickers between two spots constantly, or part of it hangs off the screen |
| 3.6 | Press the editor's own **hide UI** button | The chip hides with the rest of the editor interface, and comes back when the UI returns | The chip stays on screen over an otherwise empty editor |
| 3.7 | Repeat 3.1–3.2 on the **other screen size** (the phone, or a smaller window on the PC) | Same result at the smaller size | Only reproduced at one size — record the resolution in the bug report |

The **status line** under the chip (the code and player count) must stay on
screen and re-centre as the text changes. A status line sliding behind a button
or off the edge is a failure even if the chip itself is fine.

---

## Phase 4 — The round update button (v1.4.11 regression)

v1.4.9 and v1.4.10 drew this button's gold arrow at 999×, and its fill covered
the whole editor in yellow. This phase proves that is fixed and has not come
back.

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 4.1 | Look at the round **update button** next to the **LIVE** chip | A green circle with the gold arrow **inside** it, the same size and style as GD's own round editor buttons | The editor is covered in flat yellow or gold; the arrow spills outside the circle |
| 4.2 | Move between build/edit/delete/view | The button stays a circle, arrow inside, never covers a toolbar | The arrow grows when the editor changes mode |
| 4.3 | Save a screenshot of the editor at this point | The screenshot shows the level, its objects and the editor UI normally | A yellow screen with only name tags and hint text visible (that was the v1.4.10 symptom) |

If phase 4 fails, stop and report it with the screenshot — everything after it
is untrustworthy on a screen the mod is painting over.

---

## Phase 5 — Objects: add, move, rotate, scale, delete (about 1 minute)

Do each in **window A**, watch **window B**. `Edit settle delay` defaults to
0.2 s, so allow a moment after you let go.

| # | What you do (A) | What must happen (B) | A failure looks like |
| --- | --- | --- | --- |
| 5.1 | Place one object from the tab bar | The same object appears in the same place, in the same editor layer, in front of/behind the same things | Nothing appears; it appears in a different place; it appears behind objects it should be in front of |
| 5.2 | Drag it | It moves once it settles, and stays where you left it | It appears then jumps back; it moves on its own a second later |
| 5.3 | Rotate it | The same rotation | Different angle; the rotation looks applied twice |
| 5.4 | Scale it (free or snap) | The same scale | Different size |
| 5.5 | Delete it | It disappears | It stays on B's screen; it disappears on B but B's editor still counts it |
| 5.6 | Do 5.1–5.5 in the opposite direction (B edits, A watches) | The same results | Sync works one way only — a very different bug, note it as such |

---

## Phase 6 — Deep sync: a property edit that does not move the object

`Sync object property edits` is on by default and rescans every object's save
string periodically, so allow a few seconds rather than a frame.

| # | What you do (A) | What must happen (B) | A failure looks like |
| --- | --- | --- | --- |
| 6.1 | Select a trigger, **Edit Object**, change a setting that does not move it (for example the target group or a duration) | B's copy holds the same value when B opens it | The object looks the same but its settings differ |
| 6.2 | Assign a **colour channel** to an object (Edit Object → colour), then change that channel's colour in the palette | Both editors show the new colour | One editor keeps the old colour until the level is reloaded |
| 6.3 | Give an object a **group ID** (Edit Group), then use that group on another object | The group matches on both sides | The group number differs; the group is on a different object |
| 6.4 | Edit text on a text object | The same text | Old text, or no text |

---

## Phase 7 — Undo must only ever undo your own work

Two separate checks. Both matter: the first is the feature, the second is the
one that used to move other people's objects.

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 7.1 | A places an object, then A presses **undo** | A's object is removed on both sides | Undo does nothing; undo removes an object A did not place |
| 7.2 | A places an object. B moves that object. Then **A** presses **undo** | A's undo does **not** move, restore or delete B's edit. The object stays where B put it | The object snaps back to where it was before B moved it — this is the bug this check exists for |
| 7.3 | Same as 7.2, but B **deletes** A's object, then A presses undo | Undo does not bring the object back over B's delete | The object reappears |
| 7.4 | A drags an object while B drags the same object at the same time | The two editors settle on one result, without the object bouncing back and forth | The object oscillates; one side keeps snapping back |

---

## Phase 8 — Level header changes from the player who is not the host

The whole level header is shared and the last change wins, from either player.

| # | What you do (B, the joiner) | What must happen (A, the host) | A failure looks like |
| --- | --- | --- | --- |
| 8.1 | Change the **song** (to one both machines have) | A's editor starts the new track, not the old one | A hears the old song until the level is reloaded |
| 8.2 | Change the **background** and **ground** | A's editor changes to match | A keeps its own background |
| 8.3 | Open the colour palette and change a colour, then flick to another **colour page** | The changed colour reaches A; merely paging through colours does **not** move A's palette window | Paging alone throws A's palette around, or the colour change never arrives |
| 8.4 | Change the level start settings (for example speed or game mode) | A matches | Only the editor that made the change shows it |

---

## Phase 9 — Save on both sides and compare the files

The real test of "everything the editor saves is synced". Both players save the
level, then the two saved copies are compared on disk.

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 9.1 | Both players save the level in the editor | Both saves complete with no error | A save fails; one side shows a stale level |
| 9.2 | Get each saved copy out as a `.gmd` file (your usual export path — the mod itself does not export files) | You have `a.gmd` and `b.gmd` | You cannot get a `.gmd` out — note the platform in the report; this phase is then untested |
| 9.3 | `cmp a.gmd b.gmd` | Identical, no output | `differ: byte N, line M` |
| 9.4 | If they differ: `tr ';' '\n' < a.gmd \| sort > a.txt` and the same for `b.gmd`, then `diff a.txt b.txt` | The only differences are in fields that are deliberately local (see below) — nothing in the object data | Whole objects present on one side only; group IDs, colour channels or trigger settings that differ |

**Differences that are expected, not bugs.** These are documented as staying
local, so a byte-identical result is the goal only when both sides started from
the same level and did the same work:

- the level's **next unique id counter** (unique ids are kept local on purpose,
  so a trigger or group target cannot point at the other player's object),
- level **name and description** (only if the two sides started from different
  level files),
- **locked editor layers**, saved camera positions, and the editor view toggles
  (hitboxes, preview modes, grid, ignore damage).

Everything else — objects, groups, colours, Z order, layers, Extra settings, the
header — must match. A difference in the object list is always a bug.

---

## Phase 10 — Leave and rejoin

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 10.1 | B presses **Leave** | B's level is untouched; B's editor keeps working; A sees the player count drop | B's level changes; B is kicked to the menu; A still counts B as present |
| 10.2 | B presses **LIVE** → **Rejoin** | B is back in the same room with the same code, and the two levels are still in step | *No session with that code*; B rejoins but the levels have drifted |
| 10.3 | A presses **Leave** while B is inside | The room passes to B, or B is returned to the menu if B has not finished syncing | A crash; B stuck on a frozen editor; both players dropped |
| 10.4 | Last player leaves | The code stops being listed in **Browse rooms** and can be reused | The empty room stays listed forever |

---

## Phase 11 — Update checks

| # | What you do | What must happen | A failure looks like |
| --- | --- | --- | --- |
| 11.1 | Tap the round **update button** next to the **LIVE** chip | A popup shows the version you have (and the last check's answer) with **Check now** | No popup; the game freezes; the popup shows a different version than the footer |
| 11.2 | Press **Check now** when you are on the newest build | The answer is *up to date*; nothing is downloaded or installed | It offers to install the version you already have |
| 11.3 | **LIVE** → **Server setup** → **Check for updates** | The footer updates with the same answer | The footer stays blank or keeps an old answer |
| 11.4 | If a newer release genuinely exists: let the prompt install it | It downloads, verifies the checksum, and asks you to restart; the new version is what loads after the restart | A checksum error; a half-written mod that Geode will not load; the old version still loading |

Leave **Install updates automatically** on unless you are specifically testing
with it off.

---

## Recording the result

Copy this into the report and mark each phase:

| Phase | Result | Notes |
| --- | --- | --- |
| 1 Relay launch | pass / fail / not run | |
| 2 Connect and join | pass / fail / not run | |
| 3 Chip placement | pass / fail / not run | include screen sizes |
| 4 Update button arrow | pass / fail / not run | attach the screenshot |
| 5 Objects | pass / fail / not run | note which direction failed |
| 6 Deep sync | pass / fail / not run | |
| 7 Undo | pass / fail / not run | 7.2 is the important one |
| 8 Header | pass / fail / not run | |
| 9 Save and compare | pass / fail / not run | attach both `.gmd` files if they differ |
| 10 Leave and rejoin | pass / fail / not run | |
| 11 Update checks | pass / fail / not run | |

A phase that was not run is written as *not run*. It is never written as a pass.

---

## Bug report template

Paste this into the issue and fill it in. A report without the version and the
log lines usually cannot be acted on.

```
What happened:

What I expected:

Phase and step (for example "Phase 7, step 7.2"):

Reproduced how many times:  once / every time

--- environment ---
Mod version (Server setup footer, both sides):
Platform(s):            Windows / Android64 / other
Geode / GD version:
Screen(s):
Relay:                  direct LAN  /  via tunnel (cloudflared)  /  other
Relay panel address shown:

--- windows ---
Host was:               window A / window B  (PC or phone)
Two windows on one PC?  yes / no

--- evidence ---
Screenshot attached:    yes / no
Level saved on both sides?  yes / no
If saving differs, a.gmd and b.gmd attached:  yes / no
Geode log lines (everything mentioning "Live Editor", from the moments
before the problem to just after it):

```

**Before sending, check the log lines are the ones from *after* the problem
started.** A log that stops before the failure is a log that cannot explain it.
