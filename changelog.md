# v1.5.1

- **A failed connection says what went wrong.** When the relay could not be
  reached at all, **Server setup -> Test** showed the raw transport number, for
  example `The relay replied HTTP -6.` That is not an HTTP status: `-6` is the
  connection layer saying the address name does not exist. Each number is now
  one short sentence that fits the status line and says what to do. For `-6` it
  reads **Relay address not found. Copy the address it prints now.** - the usual
  cause is a free `trycloudflare` tunnel address that was saved before the relay
  or its tunnel restarted, because that address changes every time. Other
  numbers map to their own advice: connection refused (is Start Relay open?),
  timeout, secure connection failed, connection broke. Hosting or joining a
  session before the relay answers uses the same sentences, and the update
  check no longer shows `HTTP -6` either.

# v1.5.0

- **The LIVE chip and the update button stopped taking over the editor.** They
  were being placed on top of the EDIT OBJ / COLOR / HSV column because of how
  Geometry Dash exposes that column: its editor bars are menus whose own content
  size is zero, and a node's bounding box in cocos2d says nothing about its
  children. The mod asked the column where it was and was told "nowhere", so it
  treated that corner as free space. Each control is now measured as the union
  of itself and everything inside it. On top of that the block adapts instead of
  only moving: it drops its status line before it shrinks, shrinks before it
  will sit on a control, never grows past a third of the screen width, and when
  the editor truly leaves no gap it goes to the spot that covers the least
  rather than the middle of the screen.
- **A setting to hide the buttons.** If the chip ever gets in the way again,
  **Show the LIVE chip in the editor** in the mod's settings hides the chip and
  the round update button. A one-line escape hatch is cheaper than a broken
  screen.
- **Replace mine backs the level up first.** It is the one action here that
  throws a player's work away, and nothing kept a copy. The level's objects are
  now written to `backups/` in the mod's save folder before anything is erased,
  with the level name and a timestamp, and the ten newest are kept.
- **Copy session report in Server setup.** One press copies the version,
  platform, relay, session state, object and queue counters, scan timings, the
  updater's answer and the last error - everything a bug report needs, and
  nothing private: no token, no password, no level content.
- **Two players editing one object can see it.** Every move now carries a short
  claim on the object, and a move that has to be ignored because you are still
  dragging it says so on the chip ("pie is editing that too") instead of
  vanishing without a word. Claims expire on their own, so nobody can lock an
  object.
- **A host that vanishes takes the level no more.** The relay keeps the last
  full snapshot it saw for a room and serves it at
  `GET /api/rooms/<code>/snapshot`, so a host whose game crashes after sending
  the level no longer leaves the others with nothing. The mod asks for it when
  no host has answered after a few seconds.
- **Deep sync backs off on heavy levels.** The full rescan is now measured, and
  the gap between rescans grows with its cost instead of always firing every 2.5
  seconds - the one part of this mod that could visibly stutter a large level.
- **The relay is harder to abuse when it is public.** Per-IP limits on creating
  and joining rooms, a byte budget on stored event history (oldest events are
  dropped and clients resync, instead of the relay growing without bound), room
  snapshots written to disk with a 6-hour expiry, and an optional `RELAY_PIN`
  that makes creating or joining a room require that PIN. The long-poll is never
  rate-limited, and nothing secret is ever logged or returned.
- **Tests now gate the build.** CI runs both suites (524 portable checks and 131
  relay checks) before it will package anything, and a new
  `scripts/verify-release.sh` proves `mod.json`, the newest `changelog.md`
  heading, `dist/updates.json`, the `.sha256` files, each package's own
  `mod.json` and the byte counts in this README all agree.
- **`PLAYTEST.md`** is a ten-minute, two-window script for the playtest this mod
  still owes, including the two regression checks from this release.

# v1.4.11

- **The whole editor is no longer covered in gold.** The arrow on the round
  update button was a bare drawing node, which has no content size. Geode's
  round button fits the icon it is given by dividing by that size, so a size of
  zero made the arrow 999 times too big: its gold fill was drawn thousands of
  pixels wide and covered the entire editor the moment the button was added.
  The arrow now carries the 20x20 box it is drawn in, so it fits inside the
  button like any other icon. Nothing in your level was ever changed by this -
  it was the button, not the colour palette.

# v1.4.10

- **The level no longer turns one flat colour.** Joining a room applied the
  host's colour palette by first deleting every colour channel the host did not
  list. When the host's palette arrived empty - or in a form this build could
  not read - that deleted all of the level's colours, and objects that point at
  a channel that no longer exists are drawn in the game's default colour, so the
  whole level came out flat. Colours are now only pruned when the host's
  channels are actually there; otherwise the level keeps its palette.
- **Objects can no longer be given each other's session ids.** Reconnecting or
  resyncing reset the per-client id counter, so a new object could be handed the
  id of one the room already had. Moves, edits and deletes for the old object
  then landed on the new one - the "random" movement and wrong-rotation
  reports. The counter now only ever moves forward.
- **Unique ids stay local to each editor.** The level's next-free-id counter was
  part of the shared header, so taking the host's value made both editors hand
  out the same unique ids. Trigger and group targets refer to those ids, so a
  trigger could fire the wrong object. The counter is no longer shared.
- **Settled objects stay settled.** Positions, angles and scales are compared
  with a tolerance of a thousandth, so the dust left behind by snapping no
  longer looks like a new edit and no longer bounces tiny corrections between
  players.

# v1.4.9

- **A round update button in the editor.** Next to the LIVE chip there is now a
  green circle button with a gold arrow, in the same style as the editor's own
  round buttons. It checks for updates on its own (when the editor opens, and
  again every 15 minutes for as long as it stays open) and when you tap it, and
  a badge lights up when a newer build is waiting. Tapping it shows your version
  and the last check's answer, with **Check now**, or offers the download when
  there is something to install.
- **Auto-update no longer gives up silently.** A release whose GitHub entry
  carries no digest now gets its SHA-256 from the `.sha256` file published next
  to the package instead of being dropped, a manual check answers with a
  notification, and a failed check is retried automatically while you build.
- **Undo only touches your own edits.** Remote adds, edits and deletes have
  never been recorded in the undo history, but they left the history pointing at
  objects that had changed underneath it, so undo could move or restore another
  player's work. Whenever someone else changes an object, any undo and redo
  entry that holds it is dropped, replacing the level clears the history, and
  remote moves no longer go through the editor's undo-recording path.
- **Objects no longer move on their own.** A move from another player that
  arrives while you are still dragging an object - or within a second of your
  own move - is ignored, so two edits to the same object cannot yank it back and
  forth. Your own edit is sent and wins, and both editors end up on it.

# v1.4.8

- **Everything the editor saves now travels.** Checked against RobTop's official
  Editor Guide (GDEditor.pdf), the level file holds a few values that are not
  objects and were never shared: **Spawn Group** with its target order and
  channel, the **Guideline Creator's** timing lines, the level's lists of
  **custom song and SFX IDs** (which decide what the game downloads for Song and
  SFX Triggers), and the remaining saved Level Settings values (the legacy
  flags and the next-free-ID counter). They now travel with the header, so the
  guideline lines are drawn for everyone and two copies saved from one session
  carry the same level data.
- **What the guide covers and was already shared:** objects go over with their
  full save string - group IDs, Z layer and Z order, order/channel, both editor
  layers (EL and EL2), Extra/Extra2 options, colour channel assignments, HSV,
  blending and opacity - and the header carries game type, speed, mode,
  mini/dual/2-player, flip/reverse, BG/G/MG/font/line, song, start offset, fades,
  Don't Reset, the kS38 colours and every fixed Level Settings toggle.
- **Kept local on purpose:** level name and description, locked editor layers,
  saved camera positions and the editor view toggles (hitboxes, preview modes,
  grid, ignore damage). They are per-player and change neither the saved level
  content nor how it looks or plays.

# v1.4.7

- **Both players hear the same song.** A song change used to send only the new
  id: the other editor kept playing the track it opened with, so one player
  heard the new song and the other still heard the old one. A song change now
  starts the new track in every editor, on join as well. If the song is a custom
  one the other player has not downloaded, the game says so instead of leaving
  the old track playing without explanation.
- **Anyone's header change is shared.** Colours, song, background, font and the
  other Level Settings used to travel only from the host, so a song or palette
  picked by the other player never reached the host and the two editors drifted
  apart. Whoever changes the header now shares the whole of it and everyone
  applies it, so the last change wins and both sides match. Flicking through
  colour pages is not treated as a change, so it no longer moves the other
  player's palette window.
- **Colour edits redraw immediately.** The new palette was applied but the
  level's objects only picked it up after a reload; the editor now rebuilds
  their colour sprites on the next update.

# v1.4.6

- **The update check survives GitHub's rate limit.** GitHub limits
  unauthenticated API calls per IP and answers 403/429 once that allowance is
  used up. That no longer ends the check: the mod then reads GitHub's release
  feed, which has no such limit, and verifies the newest build against the
  `.sha256` file published beside it. The relay's `updates.json` is still used
  when the player has a relay and the feed cannot be read.
- **Check for updates in Server setup.** A new button checks immediately - also
  when automatic updates are turned off - and shows the answer under the
  buttons: `up to date`, `v1.5.0 is available`, or what went wrong.

# v1.4.5

- **Updates come from the GitHub releases.** Opening the editor now asks
  GitHub for the newest release instead of only checking the relay. When the
  installed version is older, a **Update Live Editor?** prompt shows both
  versions: **Update** downloads that release's `.geode`, verifies its size and
  SHA-256, and installs it for the next launch; **Later** keeps the current
  build. The relay's `updates.json` remains as a fallback for when GitHub cannot
  be reached.

# v1.4.4

- **Colours now match.** The level's custom colours lived in the header
  (`kS38`), which was never sent, so two players opening the colour palette saw
  different swatches. The whole colour setup is now shared on join and whenever
  the host edits it, including the colour page; channels only the host has are
  cleared so the palettes are identical rather than merged.
- **The rest of the level header travels too.** Background, ground, font, song
  offset, start position, game mode, speed and every other Level Settings value
  are applied from the host, and changes made during a session are sent to the
  room. The "Settings differ" warning is gone because there is nothing left to
  match by hand.

# v1.4.3

- **The host's song now reaches everyone.** The level song is applied when you
  join, and every song change the host makes after that is sent to the whole
  room, so both editors play, playtest and save the same music. Background,
  ground and the other level settings still stay yours; the join warning now
  says so.
- **Objects stack the same for everyone.** The editor layer an object was made
  in was being sent but never applied, so the same object could sit in front on
  one player's screen and behind on another's. Remote objects are now put in
  their host layer on join, when created, when moved and when edited.

# v1.4.2

- **Join from any level.** The README and the "Different levels" prompt now say
  that joining works from any level open in the editor, and that **Replace
  mine** copies only the host's objects - not the song, background, ground,
  font or level settings.
- **No more silent settings mismatches.** The join snapshot carries the host's
  song/background/level-header settings, and after joining the game warns when
  yours differ. Matching them stays manual.

# v1.4.1

- **A clearer start.** The README now walks through the four steps (one player
  starts the relay, everyone installs the mod, everyone connects once, the host
  creates a room) and then explains every in-game panel button by button.
- **The mod explains itself.** The LIVE window shows the one-time setup line,
  Server setup spells out the host/friend steps and says what to do after a
  successful test, New session says you will get a code to share, an empty room
  list points at New session, and the code box is labelled **CODE FROM HOST**.
- The code box now accepts exactly the relay's alphabet, so a typed code can
  only contain characters the relay actually issues.

# v1.4.0

- **The mod updates itself.** The relay folder now also serves
  `updates.json` and the `.geode` packages, so when the host drops a newer build
  in that folder every connected game downloads it, verifies its SHA-256 and
  installs it for the next launch. No manual download, no version hunting. Can
  be turned off with **Install updates automatically**.
- **The LIVE chip stays off the editor's buttons.** Instead of sitting in a
  hard-coded corner, it measures the editor's real controls (playtest, undo,
  redo, delete, the object tabs, the create/edit bars, the layer buttons and the
  position slider) plus the top and bottom toolbar bands, then searches the free
  space for a spot that touches none of them and is fully on screen. The chip and
  its status line are placed as one block, so the label cannot drift into a
  toolbar on its own. It re-checks a few times a second, so switching editor
  mode moves it instead of burying it; when nothing is free it stays in the
  middle rather than covering a toolbar. It hides with the rest of the UI.
- **Panels stay on screen.** Every panel is fitted to the display: on a small
  screen it scales down instead of hanging off the edges, and when the keyboard
  opens it is lifted and shrunk into the space that is left instead of sliding
  off the top. The geometry is unit tested with keyboards taller than the screen.
- **The panels look like one set.** One window width, three text sizes, one
  spacing rhythm and three button sizes across every window, every page laid
  out from what its lines actually measure. In Server setup the relay's version
  and the update state have their own footer line instead of sharing the
  status line, and they follow a check while the panel is open.
- The status line beside the chip stays inside the screen and re-centres as the
  code and player count change.
- **Bugs fixed:** the relay left parked long-polls open when the last player
  left a room (they now get an empty answer immediately); `OPTIONS` preflight
  responses no longer carry a body; the relay refuses to serve anything but
  `.geode` files from its own folder, so `/download/../...` is a 404.
- The version manifest is generated from the real packages by
  `scripts/make-updates.py`, which both build scripts run.

# v1.3.0

- **Setup is now two clicks.** The download includes **Start Relay** launchers
  for Windows and macOS: double-click, and if Node.js is missing they say so and
  open the download page instead of failing in a terminal.
- **Paste** in Server setup reads the address from the clipboard, tidies it and
  tests it in one tap. `192.168.1.20:3004` is enough now - the mod adds
  `http://`, the port and drops quotes, slashes and `/api/...` paths itself, so
  the address a relay prints can be pasted verbatim.
- **Copy address for friends** puts the exact address back on the clipboard.
- The Server setup panel is shorter and says who does what: one PC hosts,
  everyone else just pastes.
- `dist/START-HERE.txt` explains the whole thing in plain text for anyone who
  only downloaded the files.
- The relay prints a boxed banner with the single address to share.

# v1.2.0

- **Rooms on a shared relay.** A relay can now hold many rooms at once, each
  with its own name and optional password, and the game can browse them.
- **Browse rooms** in the window lists every room that has players in it, with
  its name, player count and a *private* marker. Join with one tap.
- **Host a session** accepts a room name and a password. Password rooms show up
  in the list but ask for the password before letting anyone in; the relay keeps
  only a hash and never sends it back.
- **Server setup** is its own panel: a numbered 1-2-3 guide, the relay address,
  **Save** and **Test connection**, plus a note about the Windows firewall.
  The relay now prints the LAN addresses friends should use.
- The **LIVE chip** moved to the bottom-right corner, above the editor's tab
  bar, and the status line sits above it instead of behind it — nothing covers
  the editor toolbar any more.
- Bigger, clearer window with a dedicated *or join with a code* row, a relay
  status line and a **Server setup** button.
- A locked room asks for its password in a small prompt instead of failing with
  a generic HTTP error, and retries the join for you.
- Friendlier errors: the relay's own message is shown (wrong password, room
  full, unknown code, unreachable server).
- The relay ships next to the packages as `dist/live-editor-relay.js`, and it
  prints the LAN address friends should use when it starts.
- Every panel is laid out from measured element heights at a size that fits a
  phone screen, so buttons and text can no longer overlap.

# v1.1.0

- New in-game window: **Host a session** / **Join** with a big session code,
  **Copy code**, a member list and **Rejoin last session**.
- The code is copied to your clipboard the moment the session starts, and it
  stays next to the LIVE button while you host. A player who joins is dropped
  into the editor as soon as the level is shared; the host keeps the window
  with the code and **Copy code**.
- The relay address can be changed and saved right in the window, with a hint
  when it points at 127.0.0.1.
- A code copied to the clipboard is filled in automatically.
- Clearer status text and friendlier connection errors.
- Host hand-over is safe: a player who has not finished downloading the level
  steps aside so a synced player takes the room, instead of sending an empty
  level to the next joiner.
- The relay no longer stores cursor updates in its event history, so a busy
  cursor cannot push real edits out of the replay window.
- Ready-built packages for Windows 64-bit and Android 64-bit, with scripts
  that rebuild both from source.

# v1.0.0

- First release.
- Host or join a shared editor session with a 5-character room code.
- Real-time sync of object creation, deletion, moves, rotation, scaling, flips
  and (with deep sync enabled) property edits such as triggers and colours.
- Join-time level verification: if your copy of the level differs from the
  host's, you can pull their version into your editor with one click.
- Coloured cursors and a member list so you can see who is in the session.
- Automatic host hand-over when the host leaves.
