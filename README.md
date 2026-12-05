# Live Editor

A [Geode](https://geode-sdk.org) mod that lets several people build in the
Geometry Dash **level editor at the same time**. Objects appear, move and
disappear on everyone's screen as they are edited, with coloured cursors for
each player.

New here? Jump to **[Quick start (two players)](#quick-start-two-players)**.

```
src/core/     portable protocol + JSON (no Geode, unit tested)
src/game/     the session: relay transport, object diffing, editor hooks, UI
server/       the relay server (Node.js, no dependencies)
tests/        portable core tests
```

---

## Quick start (two players)

**Host:** install Node.js → double-click **Start Relay** → send the address it shows.  
**Everyone else:** install the mod → **LIVE → Server setup → Paste → Test**.  
**Then:** **Host a session** / **Browse rooms** → build together.

That is the whole setup. The steps below are the same thing with the details.

> **Only one person runs the relay.** One player (whoever hosts) starts it on a
> PC and keeps it open. Everyone else installs the mod and pastes the address
> *once* — no Node.js install, no terminal, nothing else.

### 1. Install the mod (everyone)

**Ready-built (Geode v6.1.0, Geometry Dash 2.2091):**

| Platform | File |
| --- | --- |
| Windows 64-bit | [`dist/buffy.live-editor-windows-x64.geode`](dist/buffy.live-editor-windows-x64.geode) |
| Android 64-bit | [`dist/buffy.live-editor-android64.geode`](dist/buffy.live-editor-android64.geode) |

Copy the file for your platform into the game's `geode/mods` folder (or use
Geode's *Install from file*) and restart the game. Each package has a
`<file>.sha256` next to it. 32-bit Android and macOS: use the
[workflow](#build-it-online) below.

The Windows package uses the Visual C++ runtime (`MSVCP140.dll`,
`VCRUNTIME140.dll`), as any MSVC-built Geode mod does. If Geode complains about
a missing DLL, install the
[Microsoft Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

### 2. Start the relay (host only, once)

Any computer both players can reach. Only this one needs
[Node.js 18+](https://nodejs.org), and only once. Three files ship next to the
mod packages:

| File | What it is |
| --- | --- |
| `Start Relay (Windows).bat` | double-click launcher for Windows |
| `Start Relay (Mac).command` | double-click launcher for macOS |
| [`live-editor-relay.js`](dist/live-editor-relay.js) | the relay itself (source: [`server/server.js`](server/server.js)) |
| [`updates.json`](dist/updates.json) | what the mod reads to update itself (see *Updates*) |

1. No Node.js yet? Get the **LTS** installer from [nodejs.org](https://nodejs.org).
   If you skip this, the launcher opens that page for you and says so.
2. Keep the launcher and `live-editor-relay.js` in the same folder and
   double-click the launcher. On macOS, right-click → **Open** the first time.
3. A window opens and shows one address:

```
==========================================================
  Live Editor relay is running - keep this window open.

  Give your friends this address:   192.168.1.20:3004

  In game: LIVE > Server setup > Paste > Test.
==========================================================
```

Send that address to your friends and leave the window open. Closing it, or
shutting the PC down, ends every session (rooms are not saved).

No launcher, or on Linux? The command is the same thing:

```bash
node live-editor-relay.js
```

### 3. Point the game at the relay (everyone)

In Geometry Dash, open a level in the **editor**, press the **LIVE** chip (it
places itself in a free corner, clear of the editor's buttons), then **Server
setup**:

1. Press **Paste** — or type the address. `192.168.1.20:3004` is enough; the mod
   adds `http://` and the port itself.
2. Press **Test**. Green *Relay reached* means you are connected.
3. Host? **Copy address for friends** puts the exact text back on your clipboard.

Everyone uses **the same address**, including the host.

| Where your friends are | Address to use |
| --- | --- |
| Same Wi-Fi (or two windows on one PC) | the `192.168.x.x:3004` address the relay printed |
| Anywhere on the internet | the public `https://` address of the relay (VPS, container, tunnel) — see *Always-on relay* below |

> `127.0.0.1` always means *this computer*. It works for two game windows on
> one PC, never for a friend on another device.

If the relay PC runs Windows, allow Node.js through the firewall when it asks,
and let port `3004` through for private networks.

**Always-on relay.** Any host that runs Node.js 18+ works: a VPS, a container,
Railway/Render/Fly, or a machine you leave on. Use `node live-editor-relay.js`
as the start command, let the host set `PORT`, put HTTPS in front, and give
everyone that `https://` URL. `npm install` is not needed — there are no
dependencies.

### 4. Build together

**Host:** open the level → **LIVE** → **Host a session** → optionally a room
name and password → **Create session**. A 5-character code appears and is
copied to your clipboard.

**Friend:** open the same level → **LIVE** → **Browse rooms** → **Join** on the
host's room. No room list? Type the 5-character code under *or join with a
code* and press **Join**.

The joiner's window closes by itself once the level is shared, and the small
line above **LIVE** shows the code and how many people are inside. The host
keeps the code on screen until they close it.

### 5. Private rooms and codes

Every room lives on the relay you configured. On that relay:

- **Browse rooms** lists every room that has people in it, with its name, player
  count and whether it is private. Join with one tap.
- **Host a session** can give the room a **name** (shown in the list) and a
  **password**. A room with a password is private: it still appears in the
  list, but joining asks for the password.
- A room without a password is open — anyone on your relay who sees the code or
  the list can join.

Rooms hold up to 8 players. A code stays valid while its room has players; once
everyone leaves, the room is deleted and its code can be handed out again.

Passwords keep casual visitors out; they are not a security boundary. Anyone
who can reach the relay can guess one, so use a longer password on a public
relay.

## Updates

The mod updates itself. The relay folder carries `updates.json` and the `.geode`
packages next to it, so when the host replaces those files with a newer build,
every game connected to that relay notices on its next update check: it
downloads the package, compares its SHA-256 with the one in the manifest, and
replaces the installed file. Geode loads the new version the next time the game
starts. Nothing to download by hand, no version numbers to compare.

- An update check is one request to `<relay>/updates.json`, made when you open
  the editor. A relay from before this feature answers 404 and the check is
  skipped silently.
- **Install updates automatically** in the mod's settings turns it off, and the
  version you installed is kept.
- The relay prints the version it serves when it starts, so you can tell at a
  glance whether the folder is current.
- Updates come from the relay you configured: it is asked for the manifest,
  and the package that manifest names is installed. Do not point your game at a
  relay run by someone you would not accept a mod file from.
- [`scripts/make-updates.py`](scripts/make-updates.py) writes the manifest from
  the packages in `dist/` (version, size and SHA-256), and refuses to list a
  package whose own `mod.json` is a different version. Both build scripts run
  it, so the manifest always matches the files beside it.
- Windows 64-bit and Android 64-bit packages update themselves. The macOS and
  32-bit Android builds made by the CI workflow are not in the manifest, so
  those players install new versions by hand.

## Troubleshooting

| What you see | What to do |
| --- | --- |
| *Could not reach the relay* | Is `node live-editor-relay.js` still running? Does **Server setup → Test** say *Relay reached*? Is the address identical on both games? |
| Works on the host PC, not on the phone | You used `127.0.0.1`. Use the LAN address (e.g. `192.168.1.20:3004`) and allow port 3004 through the firewall. |
| **Paste** says the clipboard is empty | Copy the address again, or just type it: `192.168.1.20:3004`. |
| *No session with that code* | Codes are 5 characters, letters and numbers. The relay may have restarted, which ends all rooms. |
| *That room is full* | The room already has 8 players. |
| *That room is locked* / *Wrong password* | Ask the host for the room password. The prompt re-opens with the relay's reason. |
| *Your level differs from the host's* | You are not on the same copy of the level. **Replace mine** copies the host's version into your editor and erases yours. |
| Nothing happens when pressing **Test** | Wait a second; the relay can take a moment on a slow connection. |
| `node` is not recognised | Install Node.js 18+ and reopen the terminal — or skip the terminal and double-click **Start Relay**. |
| The launcher flashes and closes | Node.js is missing or still installing. Run the launcher again after the installer finishes. |

## Get the mod

**Build it online:** put this folder in a GitHub repository and open
**Actions → Build Geode Mod → Run workflow**. The included
[workflow](.github/workflows/build.yml) uses the official
[`geode-sdk/build-geode-mod`](https://github.com/geode-sdk/build-geode-mod)
action to build Windows, macOS, Android 32-bit and Android 64-bit, then uploads
the combined `.geode` as a downloadable artifact. Nothing has to be installed
locally, and GitHub lets you start it from the mobile app too.

**Build them here (Linux x86_64):** `scripts/build-android.sh` downloads the
Geode toolchain into `.build-cache/` and writes
`dist/buffy.live-editor-android64.geode`; `scripts/build-windows.sh` does the
same for Windows (clang-cl and lld-link from LLVM, Microsoft's Windows SDK and
C++ CRT unpacked by [xwin](https://github.com/Jake-Shadle/xwin), and Geode's
Linux→Windows CMake toolchain) and writes
`dist/buffy.live-editor-windows-x64.geode`. Both install nothing system-wide
and only need `git`, `curl`, `unzip`, `tar`, Python 3, CMake and Ninja; the
Windows script wants about 4 GB of disk for its cached toolchain and accepts
Microsoft's SDK licence for you when it first downloads it.

Everything the build depends on is pinned: the Geode SDK release tag v6.1.0,
Geode CLI 4.0.2, the Geode bindings at commit `87e339e`, Android NDK r29, and
for Windows LLVM 21.1.0, xwin 0.10.0, Windows SDK 10.0.26100, MSVC CRT
14.44.17.14 and `geode-sdk/clang-msvc-sdk` at commit `6219a83`.

On a machine that already has the
[Geode SDK](https://docs.geode-sdk.org/getting-started/), `geode build` /
`geode build -p android64` works as usual.

## Using the editor window

- The **LIVE** chip measures Geometry Dash's own editor controls when it is
  placed — playtest, undo, redo, delete, the object tabs, the create and edit
  bars, the layer buttons, the position slider and both toolbars — then searches
  the free space for a spot that touches none of them, preferring the right
  edge. It re-checks a few times a second, so changing editor mode moves it
  instead of burying it; if a display is so crowded that nothing is free it
  stays in the middle. The line beside it shows the code and how
  many players are inside, and it hides itself when you hide the editor UI.
- **Rejoin last session** on the start screen brings back the previous code, and
  **Leave session** ends it without touching your level.
- A code copied to the clipboard is filled in for you.
- **Browse rooms** refreshes every 3 seconds while it is open.

### Mismatch prompt

Joining verifies that your editor holds exactly the same objects as the host's.
If it doesn't, one prompt asks you to choose between **Leave** and **Replace
mine**. Replacing is destructive — it wipes the objects in your copy — so only
choose it on a copy you don't need.

## How syncing works

Every editor object gets a session id. Ids of objects that already existed when
the session started come from the host's snapshot; new objects get
`clientId << 32 | counter`, so two people can create objects at the same moment
without colliding.

The local editor is diffed a few times a second:

| Change | Detected by | Sent as |
| --- | --- | --- |
| New object | object appears in the editor's object list | `add` (the game's own object save string) |
| Deleted object | object disappears from the list | `remove` |
| Moved / rotated / scaled / flipped | transform comparison | `move` (cheap fields, applied directly) |
| Property edits (triggers, colours, groups, text) | periodic save-string rescan | `replace` (recreate from the save string) |

Remote edits are applied with undo entries suppressed, so the undo stack only
ever contains your own actions. Edits are debounced by the **Edit settle delay**
setting (0.2 s by default), so dragging an object doesn't flood the relay.

Transport is HTTP long-polling through [`geode::utils::web`](https://docs.geode-sdk.org/classes/geode/utils/web),
which works on Windows, macOS, Android and iOS and supports HTTPS. One poll
stays open while nothing happens; events wake it immediately. A message that
fails to send is retried instead of dropped, and cursor updates are passed
straight to whoever is polling — they are never stored, so they cannot push
real edits out of the relay's event history.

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
| `GET /updates.json` | newest version, with URL, size and SHA-256 per platform |
| `GET /download/:file.geode` | serves a package from the relay folder |

Message types: `hello`, `snapshot`, `add`, `move`, `replace`, `remove`,
`cursor`, `member-join`, `member-leave`, `host-change`, `error`. The full
encoder/decoder lives in `src/core/Protocol.cpp`.

Passwords are stored only as a SHA-256 hash, in memory, and are never returned
by any endpoint.

## Tests

The protocol layer has no Geode dependency, so it is unit tested on any machine
with a C++20 compiler:

```bash
tests/run.sh                # 368 checks
cd server && node test.js   # 83 checks, starts the real relay
```

The Geode-facing sources (`src/main.cpp`, `src/game/*.cpp`) are also compiled
against the real Geode v6.1.0 headers and the generated `2.2091` bindings by
both build scripts above — no warnings from mod code — and linked into real
packages: `dist/buffy.live-editor-android64.geode` holds an ELF aarch64 shared
object that exports `geodeImplicitEntry` and needs `Geode.android64.so`,
`libcocos2dcpp.so` and `libc++_shared.so`, and the Windows package holds a
PE32+ x86-64 DLL that exports `geodeImplicitEntry` and needs `Geode.dll`,
`libcocos2d.dll` and the MSVC/UCRT runtime, exactly like normal Geode mods.
Neither has been launched inside Geometry Dash yet — see below.

## Known limitations

- **Built and linked, but not yet played.** Both packages are real Geode
  releases, and the protocol and relay are tested, but no one has launched
  Geometry Dash with either of them. Try it on a throwaway level with a second
  player before trusting it with a real level.
- **Windows uses a stand-in for one editor call.** Geometry Dash's Windows build
  does not export `LevelEditorLayer::objectMoved`, so after a remote move the
  object's editor section is refreshed with `updateObjectSection` instead. The
  data that gets saved is unaffected, but this is the one platform-specific
  difference in the sync code, and a Windows playtest is still owed.
- Deep sync rescans every object's save string every 2.5 s; on very large
  levels turn it off in settings.
- Editor *layers* are not synced explicitly. Objects are recreated from the
  game's own save string, which carries the layer data it normally stores, but
  this has not been verified in-game.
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
  mod's save folder under `updates/` instead and the game says so.

## Settings

| Setting | Default | What it does |
| --- | --- | --- |
| Relay server URL | `http://127.0.0.1:3004` | Where the relay lives |
| Display name | empty (auto) | Name shown on your cursor |
| Edit settle delay | `0.2` s | Delay before an edit is broadcast |
| Sync object property edits | on | Periodic full rescan for trigger/colour/group changes |
| Show other players' cursors | on | Coloured cursors for other players |
| Install updates automatically | on | Take new builds from the relay (see *Updates*) |
