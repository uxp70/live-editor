# Live Editor

Build levels **together**, at the same time, in the Geometry Dash level editor.

One player runs a tiny relay server (the `server/` folder) and the others use
its address. Then everyone opens any level in the editor, presses **LIVE**, and
joins the same room. Objects you place, move, rotate, scale or delete show up on
everyone's screen, with small coloured cursors for each player.

## Setup in three steps

1. **Relay (one player only)** — double-click **Start Relay** next to the mod
   download (it needs Node.js 18+ on that one PC; it offers the installer). It
   shows one address, like `192.168.1.20:3004`. Nobody else needs Node.js.
2. **Everyone** — open a level in the editor, press the **LIVE** chip (it sits
   in a free corner, away from the editor's buttons), then **Server setup**.
   Press **Paste** (it tests the address for you), or type it and press
   **Test**. Green *Relay reached* means it works.
3. **Build** — press **Host a session** (optionally with a room name and
   password), then the others press **Browse rooms → Join** or type the
   5-character code.

`127.0.0.1` only works on the PC running the relay. Friends on the same Wi-Fi
need the `192.168.x.x` address; friends elsewhere need your public `https`
address.

## Updates

The mod keeps itself current: the relay you connect to also hands out the newest
build, so when the host updates the relay folder, your game downloads it, checks
its SHA-256 and installs it for the next start. **Install updates automatically**
in the settings turns that off.

## Rooms

- Every room lives on the relay, and **Browse rooms** lists the rooms that have
  players in them, with name, player count and whether they are private.
- Give a room a **password** to make it private. It still appears in the list,
  but joining asks for the password.
- A room without a password is open to anyone on the relay who sees it.
- Up to 8 players per room.

## Notes

- Joining works from any level open in the editor. The check compares objects:
  if yours differ, one prompt offers **Replace mine**, which copies the host's
  objects into your level and erases its objects. It does not copy the song,
  background, ground, font or level settings - those stay yours - and a
  **Settings differ** warning appears after joining when they do not match.
- Object *moves*, *creations*, *deletions* and (with deep sync on) property
  edits such as triggers, colours and groups are synchronised.
- Undo history is local: undoing your own action syncs the resulting change to
  everyone, but you can't undo someone else's edit.
- The host is just the player who created the room. If they leave, another
  synced player takes over.
- The relay only forwards messages; it stores nothing on disk. Restarting it
  ends every room.
- The **LIVE** chip places itself around the editor's own buttons, so it never
  covers the playtest, undo, tab or layer controls, and it hides when you hide
  the editor UI.

## Requirements

- Geode v6.1.0 or newer, Geometry Dash 2.2091.
- A reachable Live Editor relay (`server/server.js`, Node.js 18+). Everyone
  must use the same one.

## Credits

Made with the [Geode SDK](https://geode-sdk.org).
