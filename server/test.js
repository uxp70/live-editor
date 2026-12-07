'use strict';

/**
 * End-to-end tests for the relay. Starts the real server on an ephemeral port
 * and talks to it over HTTP exactly like the mod does.
 *
 *     node server/test.js
 */

const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');

process.env.PORT = '0';
process.env.HOST = '127.0.0.1';

// The relay serves updates from its own folder; point it at a temporary one so
// the test never writes into the repository.
const packageBody = 'pretend this is a .geode package';
const distDir = fs.mkdtempSync(path.join(os.tmpdir(), 'live-editor-dist-'));
fs.writeFileSync(
    path.join(distDir, 'updates.json'),
    JSON.stringify({
        latest: 'v9.9.9',
        notes: 'test build',
        files: { windows: { url: '/download/test-mod.geode', sha256: 'abc', size: packageBody.length } },
    })
);
fs.writeFileSync(path.join(distDir, 'test-mod.geode'), packageBody);
process.env.LIVE_EDITOR_DIST = distDir;

// A parked poll answers when POLL_TIMEOUT_MS runs out, and this suite parks
// several on purpose. Keep that wait short so the run is quick instead of
// sitting through the production 20 seconds each time.
process.env.POLL_TIMEOUT_MS = '1200';

// Snapshot files belong next to the relay by default; keep them in a temporary
// folder so a test run never writes into the repository.
const snapshotDir = fs.mkdtempSync(path.join(os.tmpdir(), 'live-editor-snapshots-'));
process.env.SNAPSHOT_DIR = snapshotDir;

const { server, rooms, internals } = require('./server.js');

let failures = 0;
let checks = 0;

function check(condition, label) {
    ++checks;
    if (!condition) {
        ++failures;
        console.error(`FAIL: ${label}`);
    }
}

function checkEqual(actual, expected, label) {
    ++checks;
    if (actual !== expected) {
        ++failures;
        console.error(`FAIL: ${label} (expected ${JSON.stringify(expected)}, got ${JSON.stringify(actual)})`);
    }
}

function waitForListening(srv) {
    if (srv.listening) return Promise.resolve();
    return new Promise((resolve) => srv.once('listening', resolve));
}

function baseUrl() {
    const address = server.address();
    return `http://127.0.0.1:${address.port}`;
}

async function api(path, options = {}) {
    const response = await fetch(baseUrl() + path, {
        method: options.method || 'GET',
        headers: { 'Content-Type': 'application/json', ...(options.headers || {}) },
        body: options.body === undefined ? undefined : JSON.stringify(options.body),
        signal: options.signal,
    });
    const text = await response.text();
    let json = null;
    try {
        json = JSON.parse(text);
    } catch {
        json = null;
    }
    return { status: response.status, json };
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// A request with headers the test chooses, for cases a browser cannot produce
// (a tunnel's Host and forwarding headers).
function rawGet(path, headers) {
    return new Promise((resolve, reject) => {
        const address = server.address();
        const request = http.request(
            { host: '127.0.0.1', port: address.port, path, headers },
            (response) => {
                let text = '';
                response.on('data', (chunk) => { text += chunk; });
                response.on('end', () => {
                    let json = null;
                    try { json = JSON.parse(text); } catch { json = null; }
                    resolve({ status: response.statusCode, json });
                });
            }
        );
        request.on('error', reject);
        request.end();
    });
}

async function main() {
    await waitForListening(server);

    // Health -----------------------------------------------------------------
    const health = await api('/api/health');
    checkEqual(health.status, 200, 'health status');
    checkEqual(health.json.service, 'live-editor-relay', 'health payload');

    // Internet play ----------------------------------------------------------
    const local = await api('/api/status');
    checkEqual(local.json.publicUrl, '', 'a loopback panel has no public address');
    checkEqual(local.json.shareAddress, local.json.lanAddress, 'without a tunnel the LAN address is the shared one');
    checkEqual(local.json.canStop, true, 'the host can stop the relay from its own panel');

    const tunneled = await rawGet('/api/status', {
        Host: 'quiet-marble-otter.trycloudflare.com',
        'X-Forwarded-Proto': 'https',
    });
    checkEqual(
        tunneled.json.publicUrl,
        'https://quiet-marble-otter.trycloudflare.com',
        'a tunnel address becomes the public address'
    );
    checkEqual(
        tunneled.json.shareAddress,
        'https://quiet-marble-otter.trycloudflare.com',
        'the tunnel address is the one handed out'
    );
    checkEqual(tunneled.json.canStop, false, 'a tunnel visitor cannot stop the relay');

    const foreignHost = await rawGet('/api/status', { Host: 'relay.example.com' });
    checkEqual(foreignHost.json.canStop, false, 'another hostname cannot stop the relay');

    process.env.PUBLIC_URL = 'https://relay.example.com/';
    const fixed = await api('/api/status');
    checkEqual(fixed.json.shareAddress, 'https://relay.example.com', 'PUBLIC_URL sets the address to share');
    delete process.env.PUBLIC_URL;

    // One-click internet play ----------------------------------------------
    // cloudflared is not installed in CI, so stand in a script that prints the
    // banner cloudflared prints and then keeps running.
    const stubDir = fs.mkdtempSync(path.join(os.tmpdir(), 'live-editor-cloudflared-'));
    const stub = path.join(stubDir, 'cloudflared');
    fs.writeFileSync(
        stub,
        '#!/bin/sh\necho "INF Requesting new quick Tunnel on trycloudflare.com..." >&2\n' +
            'sleep 0.2\necho "INF |  https://quiet-marble-otter.trycloudflare.com  |" >&2\nsleep 30\n'
    );
    fs.chmodSync(stub, 0o755);
    process.env.CLOUDFLARED_BIN = stub;

    checkEqual((await api('/api/status')).json.tunnel.available, true, 'cloudflared is detected');
    checkEqual((await api('/api/tunnel', { method: 'POST', body: {} })).status, 200, 'opening the internet answers 200');
    const opened = await api('/api/status');
    checkEqual(
        opened.json.shareAddress,
        'https://quiet-marble-otter.trycloudflare.com',
        'the tunnel address becomes the one to share'
    );
    checkEqual(opened.json.tunnel.running, true, 'the panel knows the tunnel is up');

    const tunnelClosed = await api('/api/tunnel/stop', { method: 'POST', body: {} });
    checkEqual(tunnelClosed.json.tunnel.running, false, 'the tunnel can be turned off');
    checkEqual((await api('/api/status')).json.shareAddress, local.json.shareAddress, 'the LAN address returns after the tunnel');
    delete process.env.CLOUDFLARED_BIN;
    fs.rmSync(stubDir, { recursive: true, force: true });

    // Create a room ----------------------------------------------------------
    const host = await api('/api/rooms', { method: 'POST', body: { name: 'Host' } });
    checkEqual(host.status, 200, 'create room status');
    check(host.json.ok === true, 'create room ok');
    check(/^[A-Z2-9]{5}$/.test(host.json.code), 'room code format');
    checkEqual(host.json.clientId, 1, 'host client id');
    check(host.json.token.length >= 32, 'host token is long');
    checkEqual(host.json.members.length, 1, 'room starts with one member');

    const code = host.json.code;
    const hostToken = host.json.token;

    // Joining ----------------------------------------------------------------
    const friend = await api(`/api/rooms/${code}/join`, { method: 'POST', body: { name: '  Friend  ' } });
    checkEqual(friend.status, 200, 'join status');
    checkEqual(friend.json.clientId, 2, 'friend client id');
    checkEqual(friend.json.members.length, 2, 'room now has two members');
    checkEqual(friend.json.members[1].name, 'Friend', 'names are trimmed');
    check(friend.json.members[0].color !== friend.json.members[1].color, 'members get distinct colours');

    // The host sees the join, the joiner does not get its own join echo ------
    const hostPoll = await api(`/api/rooms/${code}/events?token=${hostToken}&since=0`);
    checkEqual(hostPoll.status, 200, 'host poll status');
    const joinEvents = (hostPoll.json.events || []).filter((event) => event.type === 'member-join');
    checkEqual(joinEvents.length, 1, 'host is told about the join');
    checkEqual(joinEvents[0].member.name, 'Friend', 'join event carries the name');
    checkEqual(joinEvents[0].from, 2, 'join event carries the sender');

    // Clients start polling from the sequence number handed out on join, so a
    // newcomer never replays edits (or joins) that happened before it arrived.
    const friendPoll = await api(`/api/rooms/${code}/events?token=${friend.json.token}&since=${friend.json.seq}`);
    checkEqual((friendPoll.json.events || []).length, 0, 'joiner does not see its own join');

    // Long polling wakes up when someone else sends ---------------------------
    const started = Date.now();
    const pendingPoll = api(`/api/rooms/${code}/events?token=${hostToken}&since=${hostPoll.json.seq}`);
    await sleep(120);
    const sendCursor = await api(`/api/rooms/${code}/send?token=${friend.json.token}`, {
        method: 'POST',
        body: { type: 'cursor', x: 12.5, y: 30 },
    });
    checkEqual(sendCursor.status, 200, 'send cursor status');
    const woke = await pendingPoll;
    const elapsed = Date.now() - started;
    check(elapsed < 5000, `long poll woke quickly (${elapsed}ms)`);
    const cursorEvents = (woke.json.events || []).filter((event) => event.type === 'cursor');
    checkEqual(cursorEvents.length, 1, 'host receives the cursor');
    checkEqual(cursorEvents[0].from, 2, 'cursor keeps its sender');
    checkEqual(cursorEvents[0].x, 12.5, 'cursor x survives');
    checkEqual(cursorEvents[0].y, 30, 'cursor y survives');

    // Cursors are ephemeral: they neither advance the room sequence nor replay
    const beforeCursor = hostPoll.json.seq;
    await api(`/api/rooms/${code}/send?token=${friend.json.token}`, {
        method: 'POST',
        body: { type: 'cursor', x: 1, y: 2 },
    });
    const afterCursor = await api(`/api/rooms/${code}/events?token=${hostToken}&since=${beforeCursor}`);
    checkEqual(afterCursor.json.seq, beforeCursor, 'a cursor does not advance the room sequence');
    checkEqual((afterCursor.json.events || []).length, 0, 'a cursor with no poll open is not replayed');

    // Targeted messages ------------------------------------------------------
    const snapshotSeq = hostPoll.json.seq; // stale on purpose; server uses latest seq
    await api(`/api/rooms/${code}/send?token=${hostToken}`, {
        method: 'POST',
        body: { type: 'snapshot', to: 2, objects: [[4294967297, '1,15,2,15;']] },
    });
    const friendAfterSnapshot = await api(`/api/rooms/${code}/events?token=${friend.json.token}&since=${friendPoll.json.seq}`);
    const snapshotEvents = (friendAfterSnapshot.json.events || []).filter((event) => event.type === 'snapshot');
    checkEqual(snapshotEvents.length, 1, 'targeted snapshot reaches the joiner');
    checkEqual(snapshotEvents[0].to, 2, 'snapshot is addressed');
    checkEqual(snapshotEvents[0].objects[0][0], 4294967297, 'object id survives JSON');
    checkEqual(snapshotEvents[0].objects[0][1], '1,15,2,15;', 'object data survives JSON');

    const hostAfterSnapshot = await api(`/api/rooms/${code}/events?token=${hostToken}&since=${woke.json.seq}`);
    checkEqual(
        (hostAfterSnapshot.json.events || []).filter((event) => event.type === 'snapshot').length,
        0,
        'sender does not receive its own targeted message'
    );

    // Targeted messages to unknown members are dropped, not an error ---------
    const dropped = await api(`/api/rooms/${code}/send?token=${hostToken}`, {
        method: 'POST',
        body: { type: 'snapshot', to: 999, objects: [] },
    });
    checkEqual(dropped.status, 200, 'targeted message to a ghost is dropped');
    checkEqual(dropped.json.dropped, true, 'drop is reported');

    // Big payloads -----------------------------------------------------------
    const bigObjects = [];
    for (let i = 0; i < 2000; ++i) {
        bigObjects.push([4294967297 + i, `1,${i},2,${i},3,0,21,1,22,2,25,1,28,1,32,1,128,1;`]);
    }
    const bigSend = await api(`/api/rooms/${code}/send?token=${hostToken}`, {
        method: 'POST',
        body: { type: 'snapshot', to: 2, objects: bigObjects },
    });
    checkEqual(bigSend.status, 200, 'large snapshot accepted');
    const bigPoll = await api(`/api/rooms/${code}/events?token=${friend.json.token}&since=${friendAfterSnapshot.json.seq}`);
    const bigEvents = (bigPoll.json.events || []).filter((event) => event.type === 'snapshot');
    checkEqual(bigEvents.length, 1, 'large snapshot delivered');
    checkEqual(bigEvents[0].objects.length, 2000, 'all objects delivered');

    // Leaving ----------------------------------------------------------------
    const leave = await api(`/api/rooms/${code}/leave?token=${friend.json.token}`, { method: 'POST' });
    checkEqual(leave.status, 200, 'leave status');
    const hostAfterLeave = await api(`/api/rooms/${code}/events?token=${hostToken}&since=${bigPoll.json.seq}`);
    const leaveEvents = (hostAfterLeave.json.events || []).filter((event) => event.type === 'member-leave');
    checkEqual(leaveEvents.length, 1, 'host is told about the leave');

    const friendGone = await api(`/api/rooms/${code}/events?token=${friend.json.token}&since=0`);
    checkEqual(friendGone.status, 403, 'left members can no longer poll');

    // Host promotion ---------------------------------------------------------
    const second = await api(`/api/rooms/${code}/join`, { method: 'POST', body: { name: 'Second' } });
    checkEqual(second.json.clientId, 3, 'second joiner gets the next id');
    await api(`/api/rooms/${code}/leave?token=${hostToken}`, { method: 'POST' });
    const promoted = await api(`/api/rooms/${code}/events?token=${second.json.token}&since=0`);
    const hostChanges = (promoted.json.events || []).filter((event) => event.type === 'host-change');
    check(hostChanges.length >= 1, 'remaining member is promoted to host');
    checkEqual(promoted.json.host, 3, 'promoted member is the host');
    await api(`/api/rooms/${code}/leave?token=${second.json.token}`, { method: 'POST' });

    // Named and locked rooms -------------------------------------------------
    const named = await api('/api/rooms', {
        method: 'POST',
        body: { name: 'Host4', title: '  My   Build  ', password: 'sesame' },
    });
    checkEqual(named.status, 200, 'create locked room');
    checkEqual(named.json.title, 'My Build', 'title is cleaned');
    checkEqual(named.json.locked, true, 'room reports locked');

    const listing = await api('/api/rooms');
    checkEqual(listing.status, 200, 'room list status');
    const listed = (listing.json.rooms || []).find((room) => room.code === named.json.code);
    check(Boolean(listed), 'created room appears in the list');
    checkEqual(listed.players, 1, 'list shows the member count');
    checkEqual(listed.locked, true, 'list marks locked rooms');
    check(listed.title.length > 0, 'list carries the room title');
    check(!('password' in listed) && !('passwordHash' in listed), 'list never exposes the password');

    const noPassword = await api(`/api/rooms/${named.json.code}/join`, { method: 'POST', body: { name: 'Nope' } });
    checkEqual(noPassword.status, 403, 'locked room refuses a join without a password');
    check(String(noPassword.json.error).toLowerCase().includes('locked'), 'locked error explains the password');

    const wrongPassword = await api(`/api/rooms/${named.json.code}/join`, {
        method: 'POST',
        body: { name: 'Nope', password: 'wrong' },
    });
    checkEqual(wrongPassword.status, 403, 'locked room refuses a wrong password');
    checkEqual(wrongPassword.json.error, 'Wrong password.', 'wrong password message');

    const withPassword = await api(`/api/rooms/${named.json.code}/join`, {
        method: 'POST',
        body: { name: 'Guest', password: ' sesame ' },
    });
    checkEqual(withPassword.status, 200, 'locked room accepts the password');
    checkEqual(withPassword.json.members.length, 2, 'password join adds the member');
    await api(`/api/rooms/${named.json.code}/leave?token=${withPassword.json.token}`, { method: 'POST' });
    await api(`/api/rooms/${named.json.code}/leave?token=${named.json.token}`, { method: 'POST' });

    const closed = await api('/api/rooms');
    check(
        !(closed.json.rooms || []).some((room) => room.code === named.json.code),
        'empty rooms drop out of the list'
    );

    const plain = await api('/api/rooms', { method: 'POST', body: { name: 'Host5' } });
    checkEqual(plain.json.locked, false, 'a room without a password is open');
    checkEqual(plain.json.title, '', 'an unnamed room has no title');
    const plainListed = (await api('/api/rooms')).json.rooms.find((room) => room.code === plain.json.code);
    checkEqual(plainListed.title, `Session ${plain.json.code}`, 'list gives unnamed rooms a name');
    checkEqual(plainListed.locked, false, 'list marks open rooms as open');
    await api(`/api/rooms/${plain.json.code}/leave?token=${plain.json.token}`, { method: 'POST' });

    // Bad input --------------------------------------------------------------
    const host3 = await api('/api/rooms', { method: 'POST', body: { name: 'Host3' } });
    checkEqual((await api('/api/rooms/NOPE1/join', { method: 'POST', body: {} })).status, 404, 'unknown room');
    checkEqual((await api(`/api/rooms/${code}/send?token=deadbeef`, { method: 'POST', body: { type: 'add' } })).status, 403, 'bad token');
    checkEqual(
        (await api(`/api/rooms/${host3.json.code}/send?token=${host3.json.token}`, { method: 'POST', body: { nope: 1 } })).status,
        400,
        'message without type'
    );
    checkEqual((await api('/api/unknown')).status, 404, 'unknown route');

    // Reset for clients that fell too far behind -----------------------------
    const host2 = await api('/api/rooms', { method: 'POST', body: { name: 'Host' } });
    const resetPoll = await api(`/api/rooms/${host2.json.code}/events?token=${host2.json.token}&since=-1`);
    checkEqual(resetPoll.json.reset, true, 'stale since triggers a resync');

    // A relay PIN ------------------------------------------------------------
    process.env.RELAY_PIN = '4242';
    const pinMissing = await api('/api/rooms', { method: 'POST', body: { name: 'NoPin' } });
    checkEqual(pinMissing.status, 403, 'a relay with a PIN refuses a create without one');
    checkEqual(pinMissing.json.error, 'This relay needs its PIN', 'the PIN refusal is the message the mod shows');
    check(!JSON.stringify(pinMissing.json).includes('4242'), 'a refusal never echoes the PIN');

    const pinWrong = await api('/api/rooms', { method: 'POST', body: { name: 'NoPin', pin: '0000' } });
    checkEqual(pinWrong.status, 403, 'a wrong PIN is refused');

    const pinHost = await api('/api/rooms', { method: 'POST', body: { name: 'PinHost', pin: '4242' } });
    checkEqual(pinHost.status, 200, 'the right PIN creates a room');
    check(!JSON.stringify(pinHost.json).includes('4242'), 'a room answer never contains the PIN');

    const pinJoin = await api(`/api/rooms/${pinHost.json.code}/join`, { method: 'POST', body: { name: 'NoPin' } });
    checkEqual(pinJoin.status, 403, 'a join without the PIN is refused');
    const pinJoinOk = await api(`/api/rooms/${pinHost.json.code}/join`, {
        method: 'POST',
        body: { name: 'PinGuest', pin: '4242' },
    });
    checkEqual(pinJoinOk.status, 200, 'a join with the PIN is accepted');

    delete process.env.RELAY_PIN;
    const pinOff = await api('/api/rooms', { method: 'POST', body: { name: 'PinOff' } });
    checkEqual(pinOff.status, 200, 'without RELAY_PIN nothing changes');
    await api(`/api/rooms/${pinHost.json.code}/leave?token=${pinJoinOk.json.token}`, { method: 'POST' });
    await api(`/api/rooms/${pinHost.json.code}/leave?token=${pinHost.json.token}`, { method: 'POST' });
    await api(`/api/rooms/${pinOff.json.code}/leave?token=${pinOff.json.token}`, { method: 'POST' });

    // Rate limits ------------------------------------------------------------
    // A tunnel puts every request on 127.0.0.1, so the forwarded address is what
    // separates one player from another. Each burst uses its own address.
    const burstIp = { 'X-Forwarded-For': '203.0.113.9, 10.0.0.1' };
    const burstRooms = [];
    let lastCreate = null;
    for (let i = 0; i < 31; ++i) {
        lastCreate = await api('/api/rooms', { method: 'POST', body: { name: `Burst${i}` }, headers: burstIp });
        if (i < 30) burstRooms.push(lastCreate);
    }
    checkEqual(lastCreate.status, 429, 'the 31st new room from one address is refused');
    check(typeof lastCreate.json.error === 'string' && lastCreate.json.error.length > 0,
        'the rate limit explains itself in the error the mod shows');
    check(lastCreate.json.retryAfter > 0, 'the refusal says how long to wait');

    const otherIp = await api('/api/rooms', {
        method: 'POST',
        body: { name: 'Other' },
        headers: { 'X-Forwarded-For': '198.51.100.7' },
    });
    checkEqual(otherIp.status, 200, 'another address is not limited by that burst');

    const stillPolling = await api(
        `/api/rooms/${burstRooms[0].json.code}/events?token=${burstRooms[0].json.token}&since=${burstRooms[0].json.seq}`,
        { headers: burstIp }
    );
    checkEqual(stillPolling.status, 200, 'polling is never rate limited');
    await api(`/api/rooms/${otherIp.json.code}/leave?token=${otherIp.json.token}`, { method: 'POST' });
    for (const room of burstRooms) {
        await api(`/api/rooms/${room.json.code}/leave?token=${room.json.token}`, { method: 'POST', headers: burstIp });
    }

    const joinIp = { 'X-Forwarded-For': '203.0.113.20' };
    const locked2 = await api('/api/rooms', {
        method: 'POST',
        body: { name: 'Locked2', password: 'pw' },
        headers: joinIp,
    });
    let lastJoin = null;
    for (let i = 0; i < 41; ++i) {
        lastJoin = await api(`/api/rooms/${locked2.json.code}/join`, {
            method: 'POST',
            body: { name: 'Nope', password: 'bad' },
            headers: joinIp,
        });
    }
    checkEqual(lastJoin.status, 429, 'the 41st join attempt from one address is refused');
    await api(`/api/rooms/${locked2.json.code}/leave?token=${locked2.json.token}`, { method: 'POST', headers: joinIp });

    // The event history is bounded by bytes ----------------------------------
    const historyRoom = await api('/api/rooms', { method: 'POST', body: { name: 'History' } });
    process.env.RELAY_HISTORY_BYTES = '4096';
    const filler = 'x'.repeat(2048);
    for (let i = 0; i < 4; ++i) {
        await api(`/api/rooms/${historyRoom.json.code}/send?token=${historyRoom.json.token}`, {
            method: 'POST',
            body: { type: 'add', objects: [[4294967297 + i, filler]] },
        });
    }
    delete process.env.RELAY_HISTORY_BYTES;

    const trimmed = await api(`/api/rooms/${historyRoom.json.code}/events?token=${historyRoom.json.token}&since=0`);
    checkEqual(trimmed.json.reset, true, 'a room that outgrew its byte budget tells clients to resync');
    const keptBytes = JSON.stringify(trimmed.json.events || []).length;
    check(keptBytes <= 4096 + 4096, `the history is trimmed to its byte budget (${keptBytes} bytes kept)`);
    const afterTrim = await api(
        `/api/rooms/${historyRoom.json.code}/events?token=${historyRoom.json.token}&since=${trimmed.json.seq}`
    );
    checkEqual(afterTrim.status, 200, 'a trimmed room still polls normally');
    await api(`/api/rooms/${historyRoom.json.code}/leave?token=${historyRoom.json.token}`, { method: 'POST' });

    // A level survives the host leaving --------------------------------------
    const snapHost = await api('/api/rooms', { method: 'POST', body: { name: 'SnapHost' } });
    const snapCode = snapHost.json.code;
    const snapGuest = await api(`/api/rooms/${snapCode}/join`, { method: 'POST', body: { name: 'SnapGuest' } });

    await api(`/api/rooms/${snapCode}/send?token=${snapHost.json.token}`, {
        method: 'POST',
        body: { type: 'snapshot', to: snapGuest.json.clientId, total: 3, done: false, objects: [[1, '1,15;'], [2, '1,16;']] },
    });
    const halfway = await api(`/api/rooms/${snapCode}/snapshot`);
    checkEqual(halfway.json.available, false, 'a half-sent snapshot is not served as a level');

    await api(`/api/rooms/${snapCode}/send?token=${snapHost.json.token}`, {
        method: 'POST',
        body: { type: 'snapshot', to: snapGuest.json.clientId, total: 3, done: true, objects: [[3, '1,17;']] },
    });
    const snapNow = await api(`/api/rooms/${snapCode}/snapshot`);
    checkEqual(snapNow.json.available, true, 'a complete snapshot is available');
    checkEqual(snapNow.json.chunks.length, 2, 'both chunks are kept');
    checkEqual(snapNow.json.chunks[0].objects.length, 2, 'the first chunk keeps its objects');
    checkEqual(snapNow.json.chunks[1].objects[0][1], '1,17;', 'object data survives the cache');

    await api(`/api/rooms/${snapCode}/leave?token=${snapGuest.json.token}`, { method: 'POST' });
    await api(`/api/rooms/${snapCode}/leave?token=${snapHost.json.token}`, { method: 'POST' });
    // The write is debounced per room, so give it a moment to land.
    await sleep(500);

    // The room is gone (as it would be once the reaper takes it), and the level
    // is still there: that is the whole point of keeping it.
    rooms.delete(snapCode);
    const fromDisk = await api(`/api/rooms/${snapCode}/snapshot`);
    checkEqual(fromDisk.json.available, true, 'the level is still there after the room is gone');
    checkEqual(fromDisk.json.source, 'disk', 'it is read back from the snapshot file');
    checkEqual(fromDisk.json.chunks.length, 2, 'the file holds the whole level');

    checkEqual((await api('/api/rooms/ZZZZZ/snapshot')).json.available, false, 'an unknown code has no snapshot');
    checkEqual((await api('/api/rooms/..%2F..%2Fetc/snapshot')).status, 404, 'a path in the code is refused');

    // Every room that sent a snapshot has its own file, named after its code.
    const snapFile = path.join(snapshotDir, `${snapCode}.json`);
    check(fs.existsSync(snapFile), 'the snapshot was written to disk');
    const onDisk = JSON.parse(fs.readFileSync(snapFile, 'utf8'));
    checkEqual(onDisk.code, snapCode, 'the file is named after its own room');
    checkEqual(onDisk.chunks.length, 2, 'the file holds every chunk');

    const stale = Date.now() / 1000 - 7 * 60 * 60;
    fs.utimesSync(snapFile, stale, stale);
    const swept = await internals.sweepSnapshots();
    check(swept.removed >= 1, 'a snapshot older than six hours is swept');
    checkEqual(fs.existsSync(snapFile), false, 'the swept file is gone');
    checkEqual((await api(`/api/rooms/${snapCode}/snapshot`)).json.available, false, 'a swept level is gone');

    // CORS preflight carries no body -----------------------------------------
    const preflight = await fetch(baseUrl() + '/api/rooms', { method: 'OPTIONS' });
    checkEqual(preflight.status, 204, 'preflight answers 204');
    checkEqual(await preflight.text(), '', 'preflight has no body');

    // Updates ----------------------------------------------------------------
    const manifest = await api('/updates.json');
    checkEqual(manifest.status, 200, 'update manifest is served');
    checkEqual(manifest.json.latest, 'v9.9.9', 'manifest keeps its version');

    const download = await fetch(baseUrl() + '/download/test-mod.geode');
    checkEqual(download.status, 200, 'package is served');
    checkEqual(download.headers.get('content-type'), 'application/octet-stream', 'package content type');
    checkEqual(await download.text(), packageBody, 'package bytes arrive intact');

    const head = await fetch(baseUrl() + '/download/test-mod.geode', { method: 'HEAD' });
    checkEqual(head.status, 200, 'package supports HEAD');
    checkEqual(head.headers.get('content-length'), String(packageBody.length), 'HEAD reports the size');

    checkEqual((await api('/download/missing.geode')).status, 404, 'missing package is a 404');
    checkEqual((await api('/download/server.js')).status, 404, 'only .geode files are served');
    checkEqual((await api('/download/..%2Fserver.js')).status, 404, 'path traversal is refused');
    checkEqual((await api('/updates.json/')).status, 200, 'trailing slash still finds the manifest');

    // The last member leaving must not leave a parked poll hanging -----------
    const alone = await api('/api/rooms', { method: 'POST', body: { name: 'Alone' } });
    const parked = api(`/api/rooms/${alone.json.code}/events?token=${alone.json.token}&since=${alone.json.seq}`);
    await sleep(50);
    await api(`/api/rooms/${alone.json.code}/leave?token=${alone.json.token}`, { method: 'POST' });
    const released = await Promise.race([parked, sleep(2000).then(() => null)]);
    check(released !== null, 'leaving the last member releases parked polls');
    checkEqual(released && released.status, 200, 'released poll answers 200');
    checkEqual(released && released.json.members.length, 0, 'released poll reports an empty room');

    fs.rmSync(distDir, { recursive: true, force: true });
    fs.rmSync(snapshotDir, { recursive: true, force: true });
}

main()
    .then(() => {
        if (failures === 0) {
            console.log(`OK: ${checks} checks passed`);
            process.exit(0);
        }
        console.error(`${failures}/${checks} checks FAILED`);
        process.exit(1);
    })
    .catch((error) => {
        console.error('Test crashed:', error);
        process.exit(1);
    });
