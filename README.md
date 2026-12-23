# Live Editor

Build Geometry Dash levels **together, in the editor, live**. Objects you place,
move, rotate, scale or delete appear on everyone's screen, with a coloured
cursor for each player.

There are two pieces:

- **The mod** — everyone installs it. It adds the **LIVE** chip to the editor.
- **The relay** — one person runs it on a PC. It passes edits between players.

> **First time here? Follow [Start here](#start-here).** It is four steps and
> takes a few minutes. The rest of this file is reference material.

---

## Start here

### What you need

| Who | What they need |
| --- | --- |
| **Host** (one person) | A PC with [Node.js 18+](https://nodejs.org) and the relay files. No terminal: a panel opens in your browser. |
| **Everyone** | Geometry Dash 2.2091 with [Geode](https://geode-sdk.org) 6.1.0+, and the mod |
| **Everyone** | Any level open in the editor — the host's copy, or a scratch level if you plan to use **Replace mine** |

### The four steps

1. **Host — start the relay.** Double-click **Start Relay**. No terminal opens:
   your browser opens the **relay panel**, which shows the one address to send
   to your friends, for example `192.168.1.20:3004`. Leave the relay running.
2. **Everyone — install the mod.** Download your platform's `.geode` and put it
   in the game's `geode/mods` folder. Details in **Step 2** below.
3. **Everyone — connect once.** In the editor press **LIVE**, then
   **Server setup** → **Paste**. Paste reads the address from your clipboard and
   tests it, so there is no second press. Green **Relay reached** means you are
   connected. (Typing the address instead? Press **Test**.) The host uses the
   same address as everyone else.
4. **Host, then friends — build together.** Host: **Host a session** →
   **Create session**. Friends: open any level, then **Browse rooms** →
   **Join**, or type the 5-character code and press **Join**.

That is the whole setup. Only the host needs Node.js, and only once; there is
nothing to type. The other players install nothing except the mod.

### Which file do I need?

All of these are in [`dist/`](dist/):

| You are… | Download |
| --- | --- |
| A Windows player | [`buffy.live-editor-windows-x64.geode`](dist/buffy.live-editor-windows-x64.geode) |
| An Android player (64-bit) | [`buffy.live-editor-android64.geode`](dist/buffy.live-editor-android64.geode) |
| The host | the whole [`dist/`](dist/) folder: **Start Relay**, [`live-editor-relay.js`](dist/live-editor-relay.js) and the `.geode` packages (plus [`updates.json`](dist/updates.json) for the fallback update source) |

Every `.geode` has a `.sha256` file next to it if you want to check the download.
32-bit Android and macOS builds are made by the [CI workflow](#build-it-online);
they are not part of the automatic updates.

---

## Step 1 — Host: start the relay (once)

The relay is a small Node.js program. It keeps rooms only in memory and writes
nothing to disk; it just forwards messages between the players in a room.

**You never open a terminal.** Double-clicking the launcher starts the relay in
the background and opens the **relay panel** in your browser. That panel is the
control surface: it shows the address to share, the rooms that are open, and the
button that stops the relay.

| File | What it is |
| --- | --- |
| [`dist/Start Relay (Windows).bat`](dist/Start%20Relay%20%28Windows%29.bat) | double-click launcher for Windows |
| [`dist/relay-launcher.ps1`](dist/relay-launcher.ps1) | the Windows launcher's helper — do not run it directly |
| [`dist/Start Relay (Mac).command`](dist/Start%20Relay%20%28Mac%29.command) | double-click launcher for macOS |
| [`dist/Start Relay (Linux).sh`](dist/Start%20Relay%20%28Linux%29.sh) | launcher for Linux (`sh "Start Relay (Linux).sh"`) |
| [`dist/live-editor-relay.js`](dist/live-editor-relay.js) | the relay itself (source: [`server/server.js`](server/server.js)) |
| [`dist/updates.json`](dist/updates.json) | the update manifest the relay serves (see [Updates](#updates-automatic)) |
| [`dist/*.geode`](dist/) | the builds the relay hands out for automatic updates |

Keep the **whole `dist/` folder together**. The relay serves `updates.json`
and the `.geode` packages from its own folder, so automatic updates work only
when those files sit beside `live-editor-relay.js`.

1. **Install Node.js once** if the host PC does not have it. Get the **LTS**
   installer from [nodejs.org](https://nodejs.org). If it is missing, the
   launcher opens that page and tells you so.
2. **Keep the whole `dist/` folder together** and double-click the launcher.
   On macOS, right-click the `.command` file → **Open** the first time (macOS
   asks once). Windows may ask to allow Node.js through the firewall: allow it
   for private networks.
3. **The relay panel opens in your browser.** It is the whole interface:

   | On the panel | What it shows |
   | --- | --- |
   | **Address for your friends** | the one address to send people, in large text, with **Copy address** |
   | **Rooms right now** | live sessions with their codes and player counts, refreshed every 3 seconds |
   | **Relay details** | the mod version this relay serves, the port, uptime and players |
   | **Friends not on your Wi-Fi?** | **Open to the internet** — one button that starts a free HTTPS tunnel and turns the address above into the `https://` one friends on any network can use, plus **Turn off** |
   | **Stop the relay** | ends the relay and closes every room; shown only in the host's own browser |

4. **Send that address to your friends** and leave the relay running. Rooms are
   not saved: stopping the relay, or shutting the PC down, ends them.
   If anyone is on another network, do the **Friends not on your Wi-Fi?** card
   once: the panel then shows the public `https://` address at the top instead
   of the `192.168.x.x` one.

**Closing the panel tab does not stop the relay.** Open
`http://127.0.0.1:3004/` again whenever you need it, or double-click the
launcher once more — when a relay is already running it just reopens the panel.
Press **Stop the relay** when you are finished.

No launcher, or on a server without a browser? Run the relay directly. It
prints the same address, and the panel is still at `http://127.0.0.1:3004/`:

```bash
node live-editor-relay.js
```

If the panel does not open, read `live-editor-relay.log` in the relay folder
(and `live-editor-relay-error.log` on Windows) — it is written for you.

### Which address do I send?

| Where your friends are | Address to use |
| --- | --- |
| Same Wi-Fi (or two game windows on one PC) | the address shown on the relay panel, `192.168.x.x:3004` |
| Anywhere on the internet | the `https://` address at the top of the panel once a tunnel or public host is in front of the relay — see [Playing over the internet](#playing-over-the-internet) |

`192.168.x.x` only works on the same network. `127.0.0.1` always means *this
computer*: it works for two game windows on one PC, never for a friend on
another device.

If the relay PC runs Windows, allow Node.js through the firewall when Windows
asks, and let port `3004` through for private networks.

---

## Step 2 — Everyone: install the mod

**Ready-built, for Geode 6.1.0 and Geometry Dash 2.2091:**

| Platform | File to install |
| --- | --- |
| Windows 64-bit | [`dist/buffy.live-editor-windows-x64.geode`](dist/buffy.live-editor-windows-x64.geode) |
| Android 64-bit | [`dist/buffy.live-editor-android64.geode`](dist/buffy.live-editor-android64.geode) |

1. Download the file for your platform.
2. Put it in the game's mods folder:
   - **Windows:** `Geometry Dash\geode\mods\` — on a Steam install,
     `C:\Program Files (x86)\Steam\steamapps\common\Geometry Dash\geode\mods\`.
     You can also use **Geode → Install from file** and pick the `.geode`.
   - **Android:** use a file manager to copy the `.geode` into
     `/storage/emulated/0/Android/media/com.geode.launcher/game/geode/mods/`.
     The path is **Internal storage → Android → media → com.geode.launcher →
     game → geode → mods**. Do **not** use **Geode → Install from file** on a
     copy that is still in **Download**: Android can stop Geode from reading
     that folder, and it then reports the file as “not a valid Geode mod”.
3. Restart Geometry Dash.

**Android requires Geode 6.1.0 or newer.** Older Geode versions have an Android
file-picker bug that can produce the same “not a valid Geode mod” dialog; update
the Geode launcher before installing the mod.

The Windows package uses the Visual C++ runtime (`MSVCP140.dll`,
`VCRUNTIME140.dll`), as any MSVC-built Geode mod does. If Geode complains about
a missing DLL, install the
[Microsoft Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

The Android package is **64-bit only**. For 32-bit Android or macOS, use the
[CI workflow](#build-it-online) below.

---

## Step 3 — Everyone: connect to the relay (once)

Open a level in the **editor**, then:

1. Press the **LIVE** chip. It places itself in a free corner, away from the
   editor's buttons. Its small line says **play together** until you are in.
2. Press **Server setup**.
3. Press **Paste**. The mod reads the address you copied, tidies it, saves it
   and tests it in one press — there is nothing else to press. (You can also
   type the address and press **Test**. `192.168.1.20:3004` is enough — the mod
   adds `http://` and the port.)
4. Wait for green **Relay reached**. That means the relay answered.
5. Press **Copy address for friends** if you need the exact text again.

**Everyone uses the same address, including the host.** Save is automatic when
you press Paste or Test; the **Save** button stores an address without testing
it.

The footer at the bottom of Server setup shows the installed version and what
the updater last found, for example `v1.4.4 - up to date`. See
[Updates](#updates-automatic).

---

## Step 4 — Host and friends: build together

### Host

1. Open the level you want to build in.
2. **LIVE** → **Host a session**.
3. Optionally type a **room name** (friends see it in the list) and a
   **password** (makes the room private).
4. Press **Create session**.

A 5-character code appears and is copied to your clipboard. Send it to your
friends, or let them find the room under **Browse rooms**. Keep the window open
until they have joined; **Copy code** puts the code back on your clipboard.

### Friends

1. Open any level in the editor — the host's copy, or a scratch level if you do not have it. Joining only works while a level is open.
2. **LIVE** → **Browse rooms**.
3. Press **Join** on the host's room. A locked room asks for its password.
4. No room in the list? Type the 5-character code in the **CODE FROM HOST** box
   on the LIVE window and press **Join**.

The joiner's window closes by itself once the level has been shared. The line
under **LIVE** then shows the code and how many players are inside.

**Replace mine copies the host's objects and level header** into the level you
opened: its song, custom colours, background, ground, font, start settings and
the rest of the Level Settings values. It is not a file download. The header is
applied when you join and whenever anyone in the room changes it, so both
editors look, sound and play the same. The prompt asks about objects only,
because those are the part **Replace mine** has to erase and rebuild.

### Private rooms and codes

- **Browse rooms** lists every room that has players in it, with its name,
  player count and whether it is private. The list refreshes every 3 seconds.
- A room **with a password** is private: it still appears in the list, but
  joining asks for the password.
- A room **without a password** is open to anyone on your relay who sees it.
- Rooms hold up to **8 players**. A code stays valid while its room has players;
  when everyone leaves, the room is deleted and the code can be reused.
- Passwords keep casual visitors out. They are not a security boundary — use a
  longer password on a public relay.

### If your levels differ

Joining works from any level open in the editor. The join check compares
objects only: if your editor does not hold exactly the same objects as the
host's, one prompt offers **Leave** or **Replace mine**.

**Replace mine copies the host's objects and level header** into the level you
opened, not a file. It also **erases the objects in your copy**, so only use it
on a level you do not need. The header (song, colours, background, fonts, start
settings) is applied automatically on join, and again whenever anyone in the
room changes it; there is no settings prompt any more.

---

## In the game: what each panel does

| Panel | Where it opens | What it is for |
| --- | --- | --- |
| **LIVE chip** | in the editor | Opens the Build Together window. Its line shows the session code and player count, or **tap to fix** after an error. It hides when you hide the editor UI, and both it and the round update button move away from the editor's own controls and shrink when room is short - a third of the screen width at most. If you would rather not have them, turn off **Show the LIVE chip in the editor** in the mod's settings. |
| **Build Together** | press **LIVE** | The main window: **Host a session**, **Browse rooms**, **Rejoin**, a code box with **Join**, your relay address and **Server setup**. |
| **Server setup** | bottom of Build Together | The relay address: **Paste**, **Save**, **Test**, **Copy address for friends**, **Check for updates**, **Copy session report**. The footer shows the version and update status. **Copy session report** puts the version, platform, relay, session state, counters, scan timings and the last error on your clipboard for a bug report - it contains no token, no password and no level content. |
| **New session** | **Host a session** | An optional room name and password, then **Create session**. |
| **Rooms** | **Browse rooms** | Live room list with **Join** on each row, plus **Refresh** and **New session**. Refreshes itself every 3 seconds. |
| **Password** | joining a locked room | Type the room password and press **Join**. It is not saved anywhere. |
| **Session page** | after hosting or joining | The code in large text, room name, player list, **Copy code** and **Leave**. |

Other editor behaviour:

- **Rejoin** appears on the LIVE window when you have been in a session before.
  It reconnects to the last code.
- A 5-character code already on your clipboard is filled into the code box for
  you.
- **Leave** ends the session without touching your level.
- A code pasted from a chat also works: the box accepts exactly the letters
  and digits the relay uses (there is no `0`, `1`, `O` or `I` in a code).

---

## Updates: automatic

**Yes — the mod updates itself from the GitHub releases.** There is no version
number to compare by hand. A round button next to the **LIVE** chip in the
editor checks on its own, shows a badge when a newer build is waiting, and shows
the answer when you tap it; **Check for updates** in Server setup does the same
from the panel.

How it works:

1. When you open the editor, the mod asks GitHub for the newest release
   (`/repos/uxp70/live-editor/releases/latest`), and repeats the check every
   15 minutes while the editor stays open, so a check that failed on a bad
   moment is retried by itself. A successful **Test** in Server setup also
   starts a check, and the round **update button** next to **LIVE** — or
   **Check for updates** in Server setup — starts one whenever you press it,
   with automatic updates off too.
2. If that release is newer than the installed mod, an **Update Live Editor?**
   prompt shows both versions. **Update** downloads the release's `.geode` for
   your platform from the release itself; **Later** keeps the current build and
   the prompt returns the next time the game starts.
3. It checks the download's **size** and **SHA-256** against the release. A
   mismatch is thrown away and nothing is installed.
4. The package is written next to the installed mod, read back and hashed, then
   renamed into place. **Geode loads it the next time the game starts.**
5. The footer of Server setup shows the version in use and the last result:
   `up to date`, `v1.4.5 is available`, `downloaded v1.4.5 - restart to apply
   it`, and so on.

Controls and details:

- **Install updates automatically** in the mod's settings (on by default) turns
  the automatic check and the prompt off. The installed version is then kept;
  the round editor button and **Check for updates** still work on demand and
  report their answer as a notification.
- The round editor button shows the installed version and the last result, with
  **Check now**, or offers the download when a build is waiting.
- **GitHub's API being rate limited does not break the check.** GitHub allows
  only a limited number of unauthenticated API calls per IP and answers
  HTTP 403/429 after that. The mod then reads GitHub's release feed, which has
  no such limit, takes the newest tag from it and checks the build against the
  `.sha256` file published next to it.
- If GitHub cannot be reached at all, the updater falls back to your relay's
  `/updates.json`, so a host who keeps the packages beside the relay can still
  deliver them.
- If the platform keeps the running `.geode` locked, the verified download is
  saved in the mod's save folder under `updates/`, and the game shows a
  notification telling you to drag it into `geode/mods`.
- Only **Windows 64-bit** and **Android 64-bit** are in the release packages.
  macOS and 32-bit Android builds are installed by hand.
- Updates are installed from the release published by this repository, so
  there is no relay to trust for them.

**For the maintainer publishing an update:** bump `mod.json`, push, let CI
build the packages into `dist/`, and run
[`scripts/make-release.sh`](scripts/make-release.sh). That publishes the release
whose tag every install compares against, with the `.geode` assets clients
download. [`scripts/make-updates.py`](scripts/make-updates.py) still regenerates
`dist/updates.json`, which the relay serves as the fallback source.

---

## Troubleshooting

| What you see | What to do |
| --- | --- |
| **Could not reach the relay** | Is the relay window still open? Does **Server setup → Test** say *Relay reached*? Is the address identical on both games? |
| **Relay address not found** | The free `trycloudflare` tunnel address changes each time the relay or its tunnel restarts, so a saved one can stop existing. Open the relay panel, press **Open to the internet** again if it is off, then **Copy address** and use **Paste** in Server setup. |
| Works on the host PC, not on the phone | You used `127.0.0.1`. Use the LAN address (`192.168.1.20:3004`) and allow port 3004 through the firewall. |
| **Paste** says the clipboard is empty | Copy the address again, or type it: `192.168.1.20:3004`. |
| *No session with that code* | Codes are 5 characters, letters and numbers. The relay may have restarted, which ends all rooms. |
| *That session is full* | The room already has 8 players. |
| *That room is locked* / *Wrong password* | Ask the host for the room password. The prompt reopens with the relay's reason. |
| **The whole editor is covered in yellow or gold** | v1.4.9 and v1.4.10 drew the round update button's gold arrow at 999x, so its fill covered the editor. Update to **v1.4.11**. Your level was not touched: the objects, groups and colours are exactly as they were. |
| **The LIVE chip or the update button sits on an editor button** | They place themselves from the controls the editor actually laid out and shrink when space is short, so this should not happen. If it does, turn off **Show the LIVE chip in the editor** in the mod's settings and report it with **Server setup → Copy session report**. |
| **I lost a level after Replace mine** | Check `backups/` in the mod's save folder: the level's objects are copied there before **Replace mine** erases anything, ten newest kept. |
| **Everything is one flat colour after joining** | That was the palette bug fixed in **v1.4.10**: leave the level **without saving** once, then open it again - the file on disk keeps its colours until you save over it. |
| **Your level differs from the host's** | The objects in your open level do not match the host's. **Replace mine** copies the host's objects and level header into that level and erases its objects. |
| Nothing happens when pressing **Test** | Wait a second; the relay can take a moment on a slow connection. |
| The **LIVE** chip is missing | Check that Geode loaded (the Geode button in the main menu) and that both the mod and Geode are the versions above. |
| Android says **not a valid Geode mod** | The file is probably still in **Download**, or Geode is older than 6.1.0. Copy the `.geode` into `/storage/emulated/0/Android/media/com.geode.launcher/game/geode/mods/` with a file manager, restart, and update Geode if needed. The current Android file must be exactly **445,220 bytes**. |
| Friends see an empty room list | They are on a different relay. Everyone must use the same address. |
| **The relay panel did not open** | Open `http://127.0.0.1:3004/` yourself. If that does not load, read `live-editor-relay.log` in the relay folder. |
| **Nothing happens when I double-click Start Relay** | Node.js is missing: a download page opens instead (Windows also shows a dialog). Install the LTS version and try again. |
| **Port 3004 is already in use** | A relay is already running on this PC. Double-clicking the launcher just reopens its panel — stop that one from the panel first. |
| `node` is not recognised | Install Node.js 18+ and reopen the terminal — or skip the terminal and double-click **Start Relay**. |
| The Windows launcher flashes and closes | Node.js is missing or still installing. Run it again after the installer finishes; if the relay cannot start, Windows shows a dialog with the reason. |
| The update footer says *automatic updates are off* | Turn on **Install updates automatically** in the mod's settings. |

---

## For the host: keeping the relay online

Any host that runs Node.js 18+ works: a VPS, a container, Railway/Render/Fly, or
a machine you leave on.

- Start command: `node live-editor-relay.js` (no `npm install` — there are no
  dependencies).
- Let the host set `PORT`; the relay uses `3004` by default.
- Put HTTPS in front of it (a reverse proxy or the platform's TLS), then give
  everyone the `https://` URL.
- Rooms live in memory only. Restarting the relay ends every room.

### Playing over the internet

`192.168.x.x` addresses are private: a friend on another network cannot reach
one, and nothing in the mod changes that. What changes is the address, by
putting something public in front of the relay. The relay panel carries this as
a card, with a copy button for the command.

**Tunnel from the host PC — one button, no account**

1. Install `cloudflared` once: `winget install Cloudflare.cloudflared` on
   Windows, `brew install cloudflared` on macOS, or the binary from
   [Cloudflare's downloads page](https://developers.cloudflare.com/tunnel/downloads/).
   No account or domain is needed.
2. Open the relay panel and press **Open to the internet** on the *Friends not
   on your Wi-Fi?* card. The relay starts cloudflared itself and, a second or
   two later, shows the `https://something.trycloudflare.com` address at the top
   of the page as the one to share. That address is what makes the session reach
   players on other networks; nothing else changes.
3. Everyone pastes that address into **Server setup**, exactly like the LAN one.
   The mod accepts a full `https://` URL and keeps port 443.
4. **Turn off** on the same card closes the tunnel again (stopping the relay
   does too). Without cloudflared the card shows the download link and the
   command to run instead:

   ```bash
   cloudflared tunnel --url http://127.0.0.1:3004
   ```

   Opening the address that command prints in this browser makes the panel adopt
   it as the address to share.

The address changes every time the tunnel restarts, so send the new one each
session. The link is public — anyone who has it can reach the relay — so share
it only with the people you are building with. Because the tunnel connects from
the host itself, **Stop the relay** is hidden when the panel is opened through
the tunnel: stop the relay at `http://127.0.0.1:3004/` or close the tunnel.

**A fixed address instead**

Start the relay with `PUBLIC_URL` set to the address people should use and the
panel always advertises it, whether a tunnel is up or not:

```bash
PUBLIC_URL=https://relay.example.com node live-editor-relay.js
```

```bat
set PUBLIC_URL=https://relay.example.com
node live-editor-relay.js
```

That is also what a hosting platform needs: set `PUBLIC_URL` to the platform's
`https://` domain and the panel stops advertising a `192.168` address. Keep the
newest `.geode` files and `updates.json` beside the relay: they are the
fallback update source when GitHub cannot be reached.

---

## How syncing works

Every editor object gets a session id. Ids of objects that existed when the
session started come from the host's snapshot; new objects get
`clientId << 32 | counter`, so two people can create objects at the same moment
without colliding.

The join snapshot also carries the room's whole level header: song, custom
colours (the same `kS38` setup the game saves), background, ground, font, every
Level Settings value, Spawn Group and its target order/channel, the lines made
by the Guideline Creator, and the level's lists of custom song and SFX IDs. It
is applied on join and again whenever any player changes it, so both editors
build, play and save the same level. When the song changes, the editor is told
to play the new track instead of leaving the old one running. Only the objects
are compared by the join check; the header is taken as-is.

The local editor is diffed a few times a second:

| Change | Detected by | Sent as |
| --- | --- | --- |
| New object | object appears in the editor's object list | `add` (the game's own object save string) |
| Deleted object | object disappears from the list | `remove` |
| Moved / rotated / scaled / flipped | transform comparison | `move` (cheap fields, applied directly) |
| Property edits (triggers, colours, groups, text) | periodic save-string rescan | `replace` (recreate from the save string) |

Remote edits are applied with undo entries suppressed, so the undo stack only
ever contains your own actions. Edits are debounced by the **Edit settle delay**
setting (0.2 s by default), so dragging an object does not flood the relay.

Transport is HTTP long-polling through
[`geode::utils::web`](https://docs.geode-sdk.org/classes/geode/utils/web), which
works on Windows, macOS, Android and iOS and supports HTTPS. One poll stays open
while nothing happens; events wake it immediately. A message that fails to send
is retried instead of dropped, and cursor updates go straight to whoever is
polling — they are never stored, so they cannot push real edits out of the
relay's event history.

### Relay protocol (short version)

| Endpoint | Purpose |
| --- | --- |
| `GET /api/rooms` | rooms that currently have players; name, count, locked |
| `POST /api/rooms` | create a room; optional `title` and `password` |
| `POST /api/rooms/:code/join` | join a room; `password` for locked rooms |
| `GET /api/rooms/:code/events?token&since` | long-poll for events |
| `POST /api/rooms/:code/send?token` | broadcast an event |
| `POST /api/rooms/:code/leave?token` | leave / free the slot |
| `GET /api/health` | health check |
| `GET /api/rooms/:code/snapshot` | the last full level snapshot the relay saw for that room, so a joiner can rebuild it without the original host |
| `GET /updates.json` | newest version, with URL, size and SHA-256 per platform |
| `GET /download/:file.geode` | serves a package from the relay folder |

Message types: `hello`, `snapshot`, `add`, `move`, `replace`, `remove`,
`claim`, `cursor`, `member-join`, `member-leave`, `host-change`, `error`. The
full encoder/decoder lives in [`src/core/Protocol.cpp`](src/core/Protocol.cpp).

Passwords are stored only as a SHA-256 hash, in memory, and are never returned
by any endpoint.

### Keeping a public relay healthy

The relay enforces a few limits so one misbehaving client or a public tunnel
cannot take it down: 30 room creations and 40 joins per minute per IP address
(the long-poll is never limited, and `X-Forwarded-For` is honoured so the
limits survive a tunnel), a byte budget for a room's stored event history
(oldest events are dropped and clients resync rather than the relay growing
without bound), and at most 8 players in each of at most 500 rooms. Set
`RELAY_PIN` to require that PIN when creating or joining a room - the relay
never logs it and never sends it back. Room snapshots live under
`.live-editor-snapshots/` beside the relay and expire after 6 hours.

---

## Tests and building

### Tests

The protocol layer has no Geode dependency, so it is unit tested on any machine
with a C++20 compiler:

```bash
tests/run.sh                # 567 checks
cd server && node test.js   # 131 checks, starts the real relay
sh scripts/verify-release.sh  # mod.json, changelog, dist/ and README agree
```

### Build it online

The included [workflow](.github/workflows/build.yml) builds Windows, macOS,
Android 32-bit and Android 64-bit with the official
[`geode-sdk/build-geode-mod`](https://github.com/geode-sdk/build-geode-mod)
action and uploads the combined `.geode` as a downloadable artifact.

1. Open the repository on GitHub.
2. Open **Actions → Build Geode Mod → Run workflow**.
3. Download the **Build Output** artifact when it finishes.

Nothing has to be installed locally, and GitHub lets you start it from the
mobile app too.

Every push also runs both test suites, and packaging will not start unless they
pass. [`scripts/verify-release.sh`](scripts/verify-release.sh) checks that
`mod.json`, the newest `changelog.md` heading, `dist/updates.json`, the
`.sha256` files, each package's own `mod.json` and this README's byte counts all
agree; with `--published` it also compares every asset on the newest release.

### Build it here (Linux x86_64)

[`scripts/build-android.sh`](scripts/build-android.sh) downloads the Geode
toolchain into `.build-cache/` and writes
`dist/buffy.live-editor-android64.geode`.
[`scripts/build-windows.sh`](scripts/build-windows.sh) does the same for Windows
(clang-cl and lld-link from LLVM, Microsoft's Windows SDK and C++ CRT unpacked by
[xwin](https://github.com/Jake-Shadle/xwin), and Geode's Linux→Windows CMake
toolchain) and writes `dist/buffy.live-editor-windows-x64.geode`.

Both install nothing system-wide and only need `git`, `curl`, `unzip`, `tar`,
Python 3, CMake and Ninja. The Windows script wants about 4 GB of disk for its
cached toolchain and accepts Microsoft's SDK licence for you the first time it
downloads it. Every build also regenerates `dist/updates.json`.

Everything the build depends on is pinned: the Geode SDK release tag v6.1.0,
Geode CLI 4.0.2, the Geode bindings at commit `87e339e`, Android NDK r29, and for
Windows LLVM 21.1.0, xwin 0.10.0, Windows SDK 10.0.26100, MSVC CRT 14.44.17.14
and `geode-sdk/clang-msvc-sdk` at commit `6219a83`.

On a machine that already has the
[Geode SDK](https://docs.geode-sdk.org/getting-started/), `geode build` /
`geode build -p android64` works as usual.

### Project layout

```
src/core/     portable protocol + JSON + layout/update logic (no Geode, tested)
src/game/     the session: transport, object diffing, editor hooks, UI, updater
server/       the relay (Node.js, no dependencies)
tests/        portable core tests
scripts/      pinned Android/Windows builds and the manifest generator
```

---

## Known limitations

- **Built and linked, but not yet played.** Both packages are real Geode
  releases, and the protocol and relay are tested, but no one has launched
  Geometry Dash with either of them. [`PLAYTEST.md`](PLAYTEST.md) is the
  ten-minute two-window script for that first run. Try it on a throwaway level
  with a second player before trusting it with a real level.
- **Windows uses a stand-in for one editor call.** Geometry Dash's Windows build
  does not export `LevelEditorLayer::objectMoved`, so after a remote move the
  object's editor section is refreshed with `updateObjectSection` instead. The
  data that gets saved is unaffected, but this is the one platform-specific
  difference in the sync code, and a Windows playtest is still owed.
- Deep sync rescans every object's save string every 2.5 s by default. The time
  it takes is measured and the gap grows with it on a heavy level, up to 10 s,
  so a large level gets fewer rescans instead of a stutter; turn it off
  altogether in settings if you do not need trigger and colour edits synced.
- **Editor layers and stacking are synced.** Every object message carries the
  editor layer it was made in, and remote objects are put in that layer, so the
  same object is in front for everyone. This is what makes two screenshots of
  one level match.
- **Everything the editor saves is synced.** Objects travel with their full
  save string, so group IDs, Z layer and Z order, order/channel, both editor
  layers (EL and EL2), Extra/Extra2 options, colour channel assignments, HSV,
  blending and opacity match. The header adds Spawn Group with its target
  order/channel, the Guideline Creator's timing lines, the level's custom song
  and SFX ID lists, and the remaining saved Level Settings values, so copies
  saved from the same session carry the same level data.
- **The whole level header is synced.** The song, custom colours (including the
  24-channel palette), background, ground, font, start settings and the rest of
  Level Settings are applied on join and on every change, from whichever player
  makes it. A song change also restarts the editor music on the new track, so
  both players hear the same music, not just save the same id. If the chosen
  song is a custom one the other player does not have downloaded, the game says
  so instead of silently playing the old track.
  Colour channels only the room does not have are cleared, so the palettes
  match exactly instead of merging, and the level redraws its colours at once.
- **Undo only reverses your own edits.** Another player's adds, edits and
  deletes never enter your undo history, remote moves no longer go through the
  editor's undo-recording path, and when someone else changes an object any
  undo or redo entry that still held it is dropped. Undo can therefore never
  move or restore their work.
- Group, colour, trigger and every other object property travel inside the
  object's own save string, and the level's **next unique id counter is not
  shared**: unique ids stay local to each editor, so a trigger or group target
  cannot end up firing the other player's object.
- **A remote move cannot yank an object you are dragging.** A move that arrives
  while you are still moving an object, or within a second of your own move, is
  ignored; your edit is sent and both editors end on it.
- Level name and description, locked editor layers, saved camera positions and
  the editor view toggles (hitboxes, preview modes, grid, ignore damage) stay
  local to each player: they change neither the saved level content nor how it
  looks or plays.
- Live *drag preview* is not drawn on other players' screens: they see the
  object snap to its new place once the edit settles.
- Only one session at a time, and the relay has no persistence — restarting it
  ends every session.
- If the host leaves before your level has finished syncing, you are returned to
  the menu and the room passes to a player who has synced. If you were alone in
  the room, your editor becomes the host instead.
- A session closes itself rather than letting the levels drift apart if the relay
  stops accepting edits for about a minute (512 queued messages).
- Auto-update replaces the `.geode` file in `geode/mods`. If a platform keeps
  that file locked while the game runs, the verified download is saved to the
  mod's save folder under `updates/` and the game says so.

---

## Settings

| Setting | Default | What it does |
| --- | --- | --- |
| Relay server URL | `http://127.0.0.1:3004` | Where the relay lives |
| Display name | empty (auto) | Name shown next to your cursor |
| Edit settle delay | `0.2` s | Delay before an edit is broadcast |
| Sync object property edits | on | Periodic full rescan for trigger/colour/group changes |
| Show other players' cursors | on | Coloured cursors for other players |
| Show the LIVE chip in the editor | on | The chip and the round update button; turn off to hide both |
| Install updates automatically | on | Prompt for, download and install newer GitHub releases (see [Updates](#updates-automatic)) |
