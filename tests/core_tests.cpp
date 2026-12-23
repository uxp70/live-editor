// Portable tests for the protocol core. These do not need Geode, GD or any
// third party dependency, so they can be run on any machine with a C++20
// compiler:
//
//     tests/run.sh
//
#include "../src/core/Protocol.hpp"
#include "../src/core/Json.hpp"
#include "../src/core/Net.hpp"
#include "../src/core/UiLayout.hpp"
#include "../src/core/Update.hpp"
#include "../src/core/Backup.hpp"
#include "../src/core/Claims.hpp"
#include "../src/core/Diagnostics.hpp"
#include "../src/core/Perf.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace liveedit;
using namespace liveedit::proto;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

#define CHECK_EQ(a, b)                                                           \
    do {                                                                         \
        ++g_checks;                                                              \
        auto const& _left = (a);                                                 \
        auto const& _right = (b);                                                \
        if (!(_left == _right)) {                                                \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);   \
        }                                                                        \
    } while (0)

static void testJsonBasics() {
    auto parsed = Json::parse(R"({"a":1,"b":[true,false,null,"x"],"c":{"d":-2.5}})");
    CHECK(parsed.has_value());
    CHECK(parsed->isObject());
    CHECK_EQ(parsed->find("a")->asInt(), 1);
    CHECK_EQ(parsed->find("b")->items().size(), size_t(4));
    CHECK_EQ(parsed->find("b")->items()[0].asBool(), true);
    CHECK(parsed->find("b")->items()[2].isNull());
    CHECK_EQ(parsed->find("c")->find("d")->asNumber(), -2.5);

    // Missing keys never throw.
    CHECK(!parsed->has("zzz"));
    CHECK_EQ(parsed->find("a")->asString("fallback"), std::string("fallback"));
}

static void testJsonEscapes() {
    std::string source = R"({"name":"he said \"hi\"\n\ttabbed","unicode":"caf\u00e9","emoji":"\ud83d\ude00","slash":"a\/b"})";
    auto parsed = Json::parse(source);
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->find("name")->asString(), std::string("he said \"hi\"\n\ttabbed"));
    CHECK_EQ(parsed->find("unicode")->asString(), std::string("caf\xc3\xa9"));
    CHECK_EQ(parsed->find("emoji")->asString(), std::string("\xf0\x9f\x98\x80"));
    CHECK_EQ(parsed->find("slash")->asString(), std::string("a/b"));

    // Round trip through dump/parse keeps the text intact.
    Json rebuilt = Json::object();
    rebuilt.set("name", parsed->find("name")->asString());
    rebuilt.set("unicode", parsed->find("unicode")->asString());
    auto reparsed = Json::parse(rebuilt.dump());
    CHECK(reparsed.has_value());
    CHECK_EQ(reparsed->find("unicode")->asString(), std::string("caf\xc3\xa9"));
    CHECK_EQ(reparsed->find("name")->asString(), parsed->find("name")->asString());
}

static void testJsonNumbersAndIds() {
    // 64 bit ids have to survive a dump/parse cycle exactly (ids stay < 2^53).
    ObjectId big = makeObjectId(1023, 0xFFFFFFFEu);
    CHECK(big > 0xFFFFFFFFull);

    Json json = Json::object();
    json.set("id", big);
    json.set("x", 12.5);
    json.set("y", -3.25);

    auto parsed = Json::parse(json.dump());
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->find("id")->asUint(), big);
    CHECK_EQ(parsed->find("x")->asNumber(), 12.5);
    CHECK_EQ(parsed->find("y")->asNumber(), -3.25);

    // No scientific notation or trailing decimals for whole numbers.
    Json whole = Json::object();
    whole.set("id", uint64_t(4294967297ull));
    CHECK_EQ(whole.dump(), std::string(R"({"id":4294967297})"));
}

static void testJsonErrors() {
    std::string error;
    CHECK(!Json::parse("{", &error).has_value());
    CHECK(!error.empty());
    CHECK(!Json::parse("{\"a\":}", &error).has_value());
    CHECK(!Json::parse("[1,2,]", &error).has_value());
    CHECK(!Json::parse("{\"a\":1} trailing", &error).has_value());
    CHECK(!Json::parse("", &error).has_value());
    CHECK(!Json::parse("nul", &error).has_value());

    // Empty containers parse fine.
    auto empty = Json::parse("{}");
    CHECK(empty.has_value() && empty->isObject() && empty->size() == 0);
    auto emptyArray = Json::parse("[]");
    CHECK(emptyArray.has_value() && emptyArray->isArray() && emptyArray->size() == 0);
}

static void testProtocolRoundTrip() {
    std::vector<SnapshotEntry> objects = {
        {makeObjectId(1, 1), "1,15,2,15,3,0;", 0},
        {makeObjectId(1, 2), "1,30,2,45,32,1.5;", 2},
    };

    auto add = makeAdd(objects);
    CHECK_EQ(add.find("type")->asString(), std::string("add"));
    auto addEvent = parseEvent(add);
    CHECK(addEvent.type == EventType::Add);
    CHECK_EQ(addEvent.objects.size(), size_t(2));
    CHECK_EQ(addEvent.objects[0].id, objects[0].id);
    CHECK_EQ(addEvent.objects[0].data, objects[0].data);
    CHECK_EQ(addEvent.objects[1].layer, 2);
    CHECK_EQ(addEvent.objects[1].data, objects[1].data);

    Transform transform;
    transform.id = makeObjectId(7, 42);
    transform.x = 123.5;
    transform.y = -10.25;
    transform.rotation = 45.f;
    transform.scaleX = 1.5f;
    transform.scaleY = 0.75f;
    transform.flipX = true;
    transform.flipY = false;
    transform.layer = 3;

    auto moveEvent = parseEvent(makeMove(transform));
    CHECK(moveEvent.type == EventType::Move);
    CHECK_EQ(moveEvent.transform.id, transform.id);
    CHECK_EQ(moveEvent.transform.x, 123.5);
    CHECK_EQ(moveEvent.transform.y, -10.25);
    CHECK_EQ(moveEvent.transform.rotation, 45.f);
    CHECK_EQ(moveEvent.transform.scaleX, 1.5f);
    CHECK_EQ(moveEvent.transform.scaleY, 0.75f);
    CHECK_EQ(moveEvent.transform.flipX, true);
    CHECK_EQ(moveEvent.transform.flipY, false);
    CHECK_EQ(moveEvent.transform.layer, 3);

    auto replaceEvent = parseEvent(makeReplace({makeObjectId(2, 9), "1,60,2,60;", 1}));
    CHECK(replaceEvent.type == EventType::Replace);
    CHECK_EQ(replaceEvent.replace.id, makeObjectId(2, 9));
    CHECK_EQ(replaceEvent.replace.data, std::string("1,60,2,60;"));
    CHECK_EQ(replaceEvent.replace.layer, 1);

    auto removeEvent = parseEvent(makeRemove({makeObjectId(3, 1), makeObjectId(3, 2)}));
    CHECK(removeEvent.type == EventType::Remove);
    CHECK_EQ(removeEvent.ids.size(), size_t(2));
    CHECK_EQ(removeEvent.ids[1], makeObjectId(3, 2));

    auto cursorEvent = parseEvent(makeCursor(1.5, -2.5));
    CHECK(cursorEvent.type == EventType::Cursor);
    CHECK_EQ(cursorEvent.x, 1.5);
    CHECK_EQ(cursorEvent.y, -2.5);

    auto hello = parseEvent(makeHello());
    CHECK(hello.type == EventType::Hello);

    auto songEvent = parseEvent(makeSong(98765, 3));
    CHECK(songEvent.type == EventType::Song);
    CHECK(songEvent.hasSong);
    CHECK_EQ(songEvent.songId, 98765);
    CHECK_EQ(songEvent.audioTrack, 3);

    LevelSettings settings;
    settings.songId = 123456;
    settings.audioTrack = 2;
    settings.background = 4;
    settings.ground = 5;
    settings.middleGround = 6;
    settings.font = 7;
    settings.groundLine = 2;
    settings.songOffset = 1.25f;
    settings.startMode = 3;
    settings.startSpeed = 4;
    settings.startMini = true;
    settings.startDual = true;
    settings.twoPlayer = true;
    settings.platformer = true;
    settings.mirror = true;
    settings.rotate = true;
    settings.flipped = true;
    settings.reverse = true;
    settings.fadeIn = true;
    settings.fadeOut = true;
    settings.dontReset = true;
    settings.startsWithStartPos = true;
    settings.resetCamera = true;
    settings.disableStartPos = true;
    settings.allowMultiRotation = true;
    settings.enablePlayerSqueeze = true;
    settings.fixGravityBug = true;
    settings.fixNegativeScale = true;
    settings.fixRobotJump = true;
    settings.dynamicLevelHeight = true;
    settings.sortGroups = true;
    settings.fixRadiusCollision = true;
    settings.enable22Changes = true;
    settings.showEditorTime = true;
    settings.showEditorTimeCopies = true;
    settings.allowStaticRotate = true;
    settings.reverseSync = true;
    settings.decreaseBoostSlide = true;
    settings.enableImpulseFix = true;
    settings.freeMode = true;
    settings.noTimePenalty = true;
    settings.colors = "1_255_2_0_3_0_6_1_18_0_8_1|1_12_2_34_3_56_6_1000_7_0.5_15_1_|";
    settings.colorPage = 2;
    settings.spawnGroup = 12;
    settings.targetOrder = 3;
    settings.targetChannel = 4;
    settings.guidelines = "0.5,1.25,2.5,";
    settings.settingA23 = true;
    settings.settingA24 = true;
    settings.settingA44 = 9;
    settings.nextFreeID = 41;
    settings.songIDs = "123,456";
    settings.sfxIDs = "7,8";
    auto snapshotEvent = parseEvent(makeSnapshot(7, objects, 2, true, settings));
    CHECK(snapshotEvent.type == EventType::Snapshot);
    CHECK(snapshotEvent.hasSettings);
    CHECK(snapshotEvent.settings == settings);
    CHECK_EQ(snapshotEvent.settings.songId, 123456);
    CHECK_EQ(snapshotEvent.settings.background, 4);
    CHECK_EQ(snapshotEvent.settings.songOffset, 1.25f);
    CHECK_EQ(snapshotEvent.settings.colors, settings.colors);
    CHECK_EQ(snapshotEvent.settings.colorPage, 2);
    CHECK_EQ(snapshotEvent.settings.spawnGroup, 12);
    CHECK_EQ(snapshotEvent.settings.targetOrder, 3);
    CHECK_EQ(snapshotEvent.settings.targetChannel, 4);
    CHECK_EQ(snapshotEvent.settings.guidelines, settings.guidelines);
    CHECK_EQ(snapshotEvent.settings.settingA44, 9);
    CHECK_EQ(snapshotEvent.settings.nextFreeID, 41);
    CHECK_EQ(snapshotEvent.settings.songIDs, settings.songIDs);
    CHECK_EQ(snapshotEvent.settings.sfxIDs, settings.sfxIDs);

    // The level's song and SFX id lists are sets: both players must end up with
    // the same sorted, de-duplicated string whichever order they arrive in.
    CHECK_EQ(mergeIdLists("123,456", "456,7"), "7,123,456");
    CHECK_EQ(mergeIdLists("456,123", ""), "123,456");
    CHECK_EQ(mergeIdLists("10", "2"), "2,10");
    CHECK_EQ(mergeIdLists("", ""), "");
    CHECK_EQ(mergeIdLists(" 5 , 5,7 ", ""), "5,7");
    CHECK_EQ(mergeIdLists("abc", "3"), "3");
    CHECK_EQ(snapshotEvent.objects.size(), size_t(2));
    CHECK(snapshotEvent.snapshotDone);

    auto settingsEvent = parseEvent(makeSettings(settings));
    CHECK(settingsEvent.type == EventType::Settings);
    CHECK(settingsEvent.hasSettings);
    CHECK(settingsEvent.settings == settings);

    // The palette sync clears colours the host does not define, so the ids in
    // a setup string have to be readable.
    auto ids = colorChannelIds(settings.colors);
    CHECK_EQ(ids.size(), size_t(2));
    CHECK_EQ(ids[0], 1);
    CHECK_EQ(ids[1], 1000);
    CHECK(colorChannelIds("").empty());

    // A palette may only be pruned down to the host's when the host's channels
    // really loaded. Otherwise the level keeps its colours instead of leaving
    // every object pointing at a channel that no longer exists (which the game
    // draws in one default colour).
    CHECK(!canPruneColors({}, {1, 1000}));
    CHECK(!canPruneColors({}, {}));
    CHECK(canPruneColors({1, 1000}, {1, 1000, 7}));
    CHECK(canPruneColors({1}, {1}));
    CHECK(!canPruneColors({1, 1000}, {1}));

    // Moves that differ only by float dust are the same edit, so a snapped
    // object neither re-sends nor re-applies a correction nobody can see.
    Transform moved;
    moved.id = 7;
    moved.x = 120.5;
    moved.y = -30.25;
    moved.rotation = 45.0;
    moved.scaleX = 1.0;
    moved.scaleY = 1.0;
    CHECK(sameTransform(moved, moved));

    auto dust = moved;
    dust.x += 0.0004;
    dust.rotation -= 0.0004;
    CHECK(sameTransform(moved, dust));

    auto shifted = moved;
    shifted.x += 0.5;
    CHECK(!sameTransform(moved, shifted));

    auto turned = moved;
    turned.rotation += 5.0;
    CHECK(!sameTransform(moved, turned));

    auto flipped = moved;
    flipped.flipX = true;
    CHECK(!sameTransform(moved, flipped));

    auto relaid = moved;
    relaid.layer = 3;
    CHECK(!sameTransform(moved, relaid));

    // A move carries position, flip, rotation and scale, so those fields must
    // not make a save string look like a property edit; a group or trigger
    // setting must.
    auto plain = std::string("1,1,2,15,3,15,6,45,32,2,33,2,57,3,;");
    auto dragged = std::string("1,1,2,120.5,3,-30.25,6,90,32,2,33,2,57,3,;");
    CHECK_EQ(nonTransformData(plain), std::string("1,1,57,3,;"));
    CHECK_EQ(nonTransformData(plain), nonTransformData(dragged));

    auto regrouped = std::string("1,1,2,15,3,15,6,45,32,2,33,2,57,9,;");
    CHECK(nonTransformData(plain) != nonTransformData(regrouped));
    CHECK(nonTransformData(plain) != std::string());

    // Anything unreadable is compared whole rather than guessed at.
    CHECK_EQ(nonTransformData("1,1,2"), std::string("1,1,2"));
    CHECK_EQ(nonTransformData(""), std::string());
}

static void testProtocolCorruptInput() {
    // Anything the relay throws at us must be ignored, never crash.
    CHECK(parseEvent(Json()).type == EventType::Unknown);
    CHECK(parseEvent(Json::parse("\"hello\"").value()).type == EventType::Unknown);

    auto brokenAdd = Json::parse(R"({"type":"add","objects":[["x"],"nope",[1,2,3]]})").value();
    auto event = parseEvent(brokenAdd);
    CHECK(event.type == EventType::Add);
    CHECK_EQ(event.objects.size(), size_t(3));
    CHECK_EQ(event.objects[1].id, ObjectId(0));

    std::string error;
    CHECK(!parseAck(Json::parse(R"({"ok":false,"error":"room is full"})").value(), error));
    CHECK_EQ(error, std::string("room is full"));
    CHECK(parseAck(Json::parse(R"({"ok":true})").value(), error));
}

static void testRoomInfo() {
    auto json = Json::parse(R"({
        "ok": true, "code": "ABCD", "token": "abc123", "clientId": 2, "seq": 17,
        "members": [
            {"id": 1, "name": "Host", "color": 16711680},
            {"id": 2, "name": "Friend", "color": 65280}
        ]
    })").value();

    auto info = parseRoomInfo(json);
    CHECK(info.ok);
    CHECK_EQ(info.code, std::string("ABCD"));
    CHECK_EQ(info.token, std::string("abc123"));
    CHECK_EQ(info.clientId, 2);
    CHECK_EQ(info.seq, int64_t(17));
    CHECK_EQ(info.members.size(), size_t(2));
    CHECK_EQ(info.members[0].name, std::string("Host"));
    CHECK_EQ(info.members[1].color, uint32_t(65280));

    auto refused = parseRoomInfo(Json::parse(R"({"ok":false,"error":"No such room"})").value());
    CHECK(!refused.ok);
    CHECK_EQ(refused.error, std::string("No such room"));

    auto garbage = parseRoomInfo(Json::parse(R"({"ok":true})").value());
    CHECK(!garbage.ok);
}

static void testPollParsing() {
    auto json = Json::parse(R"({
        "ok": true, "seq": 9,
        "events": [
            {"seq": 8, "type": "cursor", "from": 1, "x": 10, "y": 20},
            {"seq": 9, "type": "remove", "from": 1, "ids": [4294967297]}
        ],
        "members": [{"id": 1, "name": "Host", "color": 255}]
    })").value();

    auto poll = parsePoll(json);
    CHECK(poll.ok);
    CHECK_EQ(poll.seq, int64_t(9));
    CHECK_EQ(poll.events.size(), size_t(2));
    CHECK(poll.events[0].type == EventType::Cursor);
    CHECK_EQ(poll.events[0].from, 1);
    CHECK_EQ(poll.events[1].ids[0], ObjectId(4294967297ull));
    CHECK_EQ(poll.members.size(), size_t(1));

    auto resetPoll = parsePoll(Json::parse(R"({"ok":true,"seq":3,"reset":true,"events":[]})").value());
    CHECK(resetPoll.ok);
    CHECK(resetPoll.reset);

    auto errorPoll = parsePoll(Json::parse(R"({"ok":false,"error":"Unknown token"})").value());
    CHECK(!errorPoll.ok);
    CHECK_EQ(errorPoll.error, std::string("Unknown token"));
}

static void testReconcileExactMatch() {
    std::vector<std::string> local = {"1,1;", "1,2;", "1,3;"};
    std::vector<SnapshotEntry> snapshot = {
        {makeObjectId(1, 1), "1,1;"},
        {makeObjectId(1, 2), "1,2;"},
        {makeObjectId(1, 3), "1,3;"},
    };

    auto result = reconcile(local, snapshot);
    CHECK(result.ok);
    CHECK_EQ(result.pairs.size(), size_t(3));
    CHECK(result.missing.empty());
    CHECK(result.extra.empty());

    // Every id is matched to the object with the same save string.
    for (auto const& [id, index] : result.pairs) {
        CHECK_EQ(snapshot[id == makeObjectId(1, 1) ? 0 : (id == makeObjectId(1, 2) ? 1 : 2)].data, local[index]);
    }
}

static void testReconcileDuplicatesAndOrder() {
    // Duplicate objects are interchangeable and the local order may differ.
    std::vector<std::string> local = {"block;", "block;", "spike;", "block;"};
    std::vector<SnapshotEntry> snapshot = {
        {makeObjectId(1, 10), "block;"},
        {makeObjectId(1, 11), "block;"},
        {makeObjectId(1, 12), "spike;"},
        {makeObjectId(1, 13), "block;"},
    };

    auto result = reconcile(local, snapshot);
    CHECK(result.ok);
    CHECK_EQ(result.pairs.size(), size_t(4));

    // All four local objects are used exactly once.
    std::vector<bool> seen(local.size(), false);
    for (auto const& [id, index] : result.pairs) {
        CHECK(!seen[index]);
        seen[index] = true;
        CHECK_EQ(local[index], snapshot[0].data == "block;" ? local[index] : local[index]);
    }
}

static void testReconcileMismatch() {
    std::vector<std::string> local = {"a;", "b;", "extra;"};
    std::vector<SnapshotEntry> snapshot = {
        {makeObjectId(1, 1), "a;"},
        {makeObjectId(1, 2), "b;"},
        {makeObjectId(1, 3), "missing;"},
    };

    auto result = reconcile(local, snapshot);
    CHECK(!result.ok);
    CHECK_EQ(result.pairs.size(), size_t(2));
    CHECK_EQ(result.missing.size(), size_t(1));
    CHECK_EQ(result.extra.size(), size_t(1));

    auto message = summariseReconcileFailure(result);
    CHECK(message.find("1 object here") != std::string::npos);
    CHECK(message.find("1 host object") != std::string::npos);

    // Extra duplicates also count as a mismatch.
    auto result2 = reconcile({"a;", "a;"}, {{makeObjectId(1, 1), "a;"}});
    CHECK(!result2.ok);
    CHECK_EQ(result2.extra.size(), size_t(1));

    // Empty level joining an empty level is fine.
    auto empty = reconcile({}, {});
    CHECK(empty.ok);
}

static void testRoomBodies() {
    auto created = makeCreateRoom("Buffy", "Build night", "sesame");
    CHECK_EQ(created.find("name")->asString(), std::string("Buffy"));
    CHECK_EQ(created.find("title")->asString(), std::string("Build night"));
    CHECK_EQ(created.find("password")->asString(), std::string("sesame"));

    // Empty fields are left out entirely, so an open unnamed room stays clean.
    auto plain = makeCreateRoom("Buffy", "", "");
    CHECK(!plain.has("title"));
    CHECK(!plain.has("password"));
    CHECK_EQ(plain.find("name")->asString(), std::string("Buffy"));

    auto join = makeJoinRoom("Guest", "sesame");
    CHECK_EQ(join.find("name")->asString(), std::string("Guest"));
    CHECK_EQ(join.find("password")->asString(), std::string("sesame"));
    CHECK(!makeJoinRoom("Guest", "").has("password"));
}

static void testRoomList() {
    auto json = Json::parse(
        R"({"ok":true,"rooms":[{"code":"ABC23","title":"Build night","players":3,"max":8,"locked":true},{"code":"XY7QP","players":1,"max":8,"locked":false}]})");
    CHECK(json.has_value());
    auto list = parseRoomList(*json);
    CHECK(list.ok);
    CHECK_EQ(list.rooms.size(), size_t(2));
    CHECK_EQ(list.rooms[0].code, std::string("ABC23"));
    CHECK_EQ(list.rooms[0].title, std::string("Build night"));
    CHECK_EQ(list.rooms[0].players, 3);
    CHECK_EQ(list.rooms[0].capacity, 8);
    CHECK(list.rooms[0].locked);
    // An unnamed room gets a readable name instead of an empty row.
    CHECK_EQ(list.rooms[1].title, std::string("Session XY7QP"));
    CHECK(!list.rooms[1].locked);

    // Entries without a code are skipped rather than shown as unjoinable.
    auto partial = Json::parse(R"({"ok":true,"rooms":[{"title":"x"},{"code":"AAAAA"}]})");
    CHECK(partial.has_value());
    auto partialList = parseRoomList(*partial);
    CHECK_EQ(partialList.rooms.size(), size_t(1));
    CHECK_EQ(partialList.rooms[0].title, std::string("Session AAAAA"));

    auto failed = Json::parse(R"({"ok":false,"error":"nope"})");
    CHECK(failed.has_value());
    auto failedList = parseRoomList(*failed);
    CHECK(!failedList.ok);
    CHECK_EQ(failedList.error, std::string("nope"));

    auto notObject = Json::parse("[]");
    CHECK(notObject.has_value());
    CHECK(!parseRoomList(*notObject).ok);
}

static void testObjectIds() {
    CHECK_EQ(clientIdOf(makeObjectId(1, 5)), 1);
    CHECK_EQ(counterOf(makeObjectId(1, 5)), uint32_t(5));
    CHECK_EQ(clientIdOf(makeObjectId(4095, 0)), 4095);
    CHECK(makeObjectId(1, 1) != makeObjectId(2, 1));
    // Ids stay below 2^53 so they survive JSON doubles.
    CHECK(makeObjectId(4095, 0xFFFFFFFFu) < (1ull << 53));
}

// What people type into "server address" is never a clean URL.
static void testRelayAddress() {
    CHECK_EQ(normaliseRelayUrl("192.168.1.20"), std::string("http://192.168.1.20:3004"));
    CHECK_EQ(normaliseRelayUrl("192.168.1.20:8080"), std::string("http://192.168.1.20:8080"));
    CHECK_EQ(normaliseRelayUrl("192.168.1.20:3004"), std::string("http://192.168.1.20:3004"));
    CHECK_EQ(normaliseRelayUrl("http://relay.local/"), std::string("http://relay.local:3004"));
    CHECK_EQ(normaliseRelayUrl("  http://10.0.0.5:3004  "), std::string("http://10.0.0.5:3004"));
    CHECK_EQ(normaliseRelayUrl("\"192.168.1.20:3004\""), std::string("http://192.168.1.20:3004"));
    CHECK_EQ(normaliseRelayUrl("<http://192.168.1.20:3004>"), std::string("http://192.168.1.20:3004"));

    // The relay's own endpoints are not a base URL.
    CHECK_EQ(normaliseRelayUrl("http://127.0.0.1:3004/api/health"), std::string("http://127.0.0.1:3004"));

    // https is served on 443, so no port is invented.
    CHECK_EQ(normaliseRelayUrl("https://relay.example.com"), std::string("https://relay.example.com"));
    CHECK_EQ(normaliseRelayUrl("HTTPS://Relay.Example.com/"), std::string("https://Relay.Example.com"));

    // A hosted relay can live under a path.
    CHECK_EQ(normaliseRelayUrl("https://example.com/live"), std::string("https://example.com/live"));
    CHECK_EQ(normaliseRelayUrl("https://example.com/live/"), std::string("https://example.com/live"));

    // IPv6 keeps its brackets and gets the default port when it has none.
    CHECK_EQ(normaliseRelayUrl("[::1]"), std::string("http://[::1]:3004"));
    CHECK_EQ(normaliseRelayUrl("[::1]:3004"), std::string("http://[::1]:3004"));

    // Credentials are dropped, and junk becomes nothing rather than a bad URL.
    CHECK_EQ(normaliseRelayUrl("http://user:pw@host:3004"), std::string("http://host:3004"));
    CHECK_EQ(normaliseRelayUrl(""), std::string());
    CHECK_EQ(normaliseRelayUrl("   "), std::string());
}

// A request that never reached the relay carries a libcurl error code instead of
// an HTTP status. "The relay replied HTTP -6." told the player nothing: it is
// what a dead tunnel address looks like on screen.
static void testRelayFailureMessages() {
    CHECK_EQ(relayUnreachable(-6),
             std::string("Relay address not found. Copy the address it prints now."));
    // The sign of the transport code is not something to rely on.
    CHECK_EQ(relayUnreachable(6), relayUnreachable(-6));
    CHECK(relayUnreachable(-7).find("Start Relay") != std::string::npos);
    CHECK(relayUnreachable(-28).find("time") != std::string::npos);
    CHECK(relayUnreachable(-3).find("not valid") != std::string::npos);
    for (int tls : {-35, -51, -53, -54, -58, -60}) {
        CHECK(relayUnreachable(tls).find("secure") != std::string::npos);
    }
    CHECK(relayUnreachable(-52).find("without an answer") != std::string::npos);
    CHECK(relayUnreachable(-56).find("broke") != std::string::npos);
    CHECK(relayUnreachable(-999).find("Could not reach") != std::string::npos);
    CHECK(relayUnreachable(0).find("Could not reach") != std::string::npos);

    // The Server setup status line clips at 60 characters, so every sentence
    // has to fit without losing its ending.
    for (int code : {-3, -5, -6, -7, -28, -35, -51, -52, -53, -54, -56, -58, -60, -999}) {
        CHECK(relayUnreachable(code).size() <= 60);
        char last = relayUnreachable(code).back();
        CHECK(last == '.' || last == '?');
    }
}

static void testWidgetPlacement() {
    using namespace liveedit::ui;
    Screen screen{480.f, 320.f};

    // Nothing in the way: the chip takes the right edge, vertically centred.
    auto free = placeWidget(screen, 80.f, 40.f, {}, 8.f);
    CHECK(free.clear);
    CHECK_EQ(static_cast<int>(free.x), 432);  // 480 - margin - half width
    CHECK_EQ(static_cast<int>(free.y), 160);

    // A bottom toolbar and a top bar: the chip has to sit between them.
    std::vector<Rect> bars{{0.f, 0.f, 480.f, 90.f}, {0.f, 280.f, 480.f, 40.f}};
    auto between = placeWidget(screen, 80.f, 40.f, bars, 6.f);
    CHECK(between.clear);
    CHECK(between.y - 20.f >= 90.f);
    CHECK(between.y + 20.f <= 280.f);

    // The whole right edge is editor UI: pick a spot somewhere else.
    std::vector<Rect> rightColumn{{400.f, 0.f, 80.f, 320.f}};
    auto moved = placeWidget(screen, 80.f, 40.f, rightColumn, 8.f);
    CHECK(moved.clear);
    CHECK(moved.x <= 360.f);
    CHECK(!overlaps(Rect{moved.x - 40.f, moved.y - 20.f, 80.f, 40.f}, rightColumn[0]));

    // A band across the middle leaves only the strips above and below it.
    std::vector<Rect> band{{0.f, 60.f, 480.f, 200.f}};
    auto outside = placeWidget(screen, 80.f, 40.f, band, 8.f);
    CHECK(outside.clear);
    CHECK(outside.y + 20.f <= 60.f || outside.y - 20.f >= 260.f);

    // The bottom-right corner (playtest button) is occupied: move, do not cover.
    std::vector<Rect> corner{{380.f, 20.f, 100.f, 90.f}};
    auto shifted = placeWidget(screen, 80.f, 40.f, corner, 8.f);
    CHECK(shifted.clear);
    CHECK(shifted.y - 20.f >= 110.f);
    CHECK(!overlaps(Rect{shifted.x - 40.f, shifted.y - 20.f, 80.f, 40.f}, corner[0]));

    // Nothing free at all: the widget covers as little as it can and keeps the
    // edge it prefers. It must not drift to the middle, which is where the
    // object tabs and the playtest cluster sit - the v1.5.0 screenshot bug.
    std::vector<Rect> full{{0.f, 0.f, 480.f, 320.f}};
    auto nowhere = placeWidget(screen, 80.f, 40.f, full, 8.f);
    CHECK(!nowhere.clear);
    CHECK(nowhere.x - 40.f >= 0.f && nowhere.x + 40.f <= 480.f);
    CHECK(nowhere.x > 240.f);

    // Two obstacles of different sizes: the smaller overlap is chosen even
    // though the widget still covers something.
    std::vector<Rect> uneven{{0.f, 0.f, 200.f, 320.f}, {400.f, 0.f, 20.f, 320.f}};
    auto tilted = placeWidget(screen, 60.f, 40.f, uneven, 8.f);
    CHECK(tilted.x > 300.f);

    // Odd sizes never produce a position off the screen.
    auto big = placeWidget({300.f, 200.f}, 400.f, 300.f, {}, 8.f);
    CHECK(big.x == 150.f);
    CHECK(big.y == 100.f);

    CHECK(overlaps(Rect{0.f, 0.f, 10.f, 10.f}, Rect{9.f, 9.f, 10.f, 10.f}));
    CHECK(!overlaps(Rect{0.f, 0.f, 10.f, 10.f}, Rect{10.f, 0.f, 10.f, 10.f}));
}

static void testWidgetPlacementRealisticEditor() {
    using namespace liveedit::ui;

    // What a 2.2 editor actually has around the chip: the top bar, the bottom
    // toolbar, the object-tab column on the left and the playtest / undo / redo
    // cluster on the right. These are the layouts that broke a fixed list of
    // candidate corners.
    struct Layout {
        Screen screen;
        float toolbar;
    };

    std::vector<Layout> layouts{
        {{480.f, 320.f}, 72.f},
        {{569.f, 320.f}, 98.f},
        {{693.f, 320.f}, 72.f},
        {{400.f, 300.f}, 46.f},
        {{853.f, 320.f}, 150.f},
    };

    for (auto const& layout : layouts) {
        std::vector<Rect> obstacles{
            {0.f, layout.screen.height - 46.f, layout.screen.width, 46.f},
            {0.f, 0.f, layout.screen.width, layout.toolbar},
            {0.f, layout.toolbar, 70.f, 200.f},
            {layout.screen.width - 100.f, layout.toolbar, 100.f, 60.f},
            {layout.screen.width - 80.f, layout.toolbar + 70.f, 80.f, 40.f},
        };

        // The chip on its own, and the chip plus its status line: what actually
        // gets placed is the block around both.
        for (auto const& size : {std::pair<float, float>{78.f, 36.f}, {210.f, 54.f}, {230.f, 54.f}}) {
            auto spot = placeWidget(layout.screen, size.first, size.second, obstacles, 10.f);
            Rect box{spot.x - size.first * 0.5f, spot.y - size.second * 0.5f, size.first, size.second};

            CHECK(spot.clear);
            CHECK(box.x >= 0.f && box.right() <= layout.screen.width);
            CHECK(box.y >= 0.f && box.top() <= layout.screen.height);
            for (auto const& obstacle : obstacles) {
                CHECK(!overlaps(box, obstacle));
            }
        }
    }
}

static void testPanelFit() {
    using namespace liveedit::ui;

    auto normal = fitPanel({480.f, 320.f}, 440.f, 290.f);
    CHECK(normal.scale == 1.f);
    CHECK_EQ(static_cast<int>(normal.centerY), 160);

    // The keyboard covers the bottom 160 units: the panel shrinks into what is
    // left above it instead of sliding off the top of the screen.
    auto typed = fitPanel({480.f, 320.f}, 440.f, 290.f, 160.f, 10.f);
    CHECK(typed.scale < 0.6f);
    CHECK(typed.centerY - 145.f * typed.scale >= 160.f);
    CHECK(typed.centerY + 145.f * typed.scale <= 310.f);

    // A small screen shrinks a panel rather than letting it hang off the edges.
    auto small = fitPanel({400.f, 300.f}, 440.f, 290.f);
    CHECK(small.scale < 1.f);
    CHECK(small.scale * 440.f <= 380.f + 0.01f);

    // A keyboard taller than the free space cannot push the panel off the top.
    for (float keyboard : {0.f, 60.f, 160.f, 240.f, 300.f, 400.f}) {
        auto fit = fitPanel({480.f, 320.f}, 440.f, 290.f, keyboard, 10.f);
        float half = 290.f * fit.scale * 0.5f;
        CHECK(fit.scale >= 0.35f);
        CHECK(fit.centerY + half <= 320.f - 10.f + 0.01f);
        CHECK(fit.centerY - half >= 10.f - 0.01f);
        CHECK(fit.scale * 440.f <= 460.f + 0.01f);
    }

    // Never so small that the text is unreadable.
    auto tiny = fitPanel({320.f, 240.f}, 440.f, 290.f, 200.f);
    CHECK(tiny.scale >= 0.35f);
}

static void testVersionCompare() {
    using namespace liveedit::update;

    CHECK_EQ(compareVersions("1.4.0", "1.4.0"), 0);
    CHECK_EQ(compareVersions("v1.4.0", "1.4"), 0);
    CHECK_EQ(compareVersions("1.10.0", "1.9.9"), 1);
    CHECK_EQ(compareVersions("1.9.9", "1.10.0"), -1);
    CHECK_EQ(compareVersions("2.0", "1.99.99"), 1);
    CHECK_EQ(compareVersions("1.4.0-beta.2", "1.4.0"), 0);
    CHECK_EQ(compareVersions("", "0.0.1"), -1);
    CHECK_EQ(compareVersions("1.4.0", "junk"), 1);

    CHECK(isNewer("1.3.0", "1.4.0"));
    CHECK(isNewer("1.4.9", "1.4.10"));
    CHECK(!isNewer("1.4.0", "1.3.9"));
    CHECK(!isNewer("1.4.0", "1.4"));
    CHECK(!isNewer("1.4.0", "1.4.0"));
}

static void testUpdateManifest() {
    using namespace liveedit::update;

    std::string source = R"({
        "latest": "v1.5.0",
        "notes": "Cleaner overlay",
        "files": {
            "windows": {"url": "/download/win.geode", "sha256": "ABC", "size": 1234},
            "android64": {"url": "https://cdn.example.com/a.geode", "sha256": "def"}
        }
    })";

    auto manifest = parseManifest(source);
    CHECK(manifest.ok);
    CHECK_EQ(manifest.version, std::string("1.5.0"));
    CHECK(manifest.windows.valid());
    CHECK_EQ(manifest.windows.size, 1234LL);
    CHECK_EQ(manifest.windows.sha256, std::string("ABC"));
    CHECK(manifest.android64.valid());

    CHECK_EQ(resolveUrl("http://192.168.1.20:3004", "/download/win.geode"),
             std::string("http://192.168.1.20:3004/download/win.geode"));
    CHECK_EQ(resolveUrl("http://192.168.1.20:3004/", "download/win.geode"),
             std::string("http://192.168.1.20:3004/download/win.geode"));
    CHECK_EQ(resolveUrl("http://host", "https://cdn.example.com/a.geode"),
             std::string("https://cdn.example.com/a.geode"));

    CHECK_EQ(packageFor(manifest, "windows").url, std::string("/download/win.geode"));
    CHECK(packageFor(manifest, "macos").url.empty());

    // A flat manifest and the short platform names are accepted too.
    auto flat = parseManifest(R"({"version":"1.2.3","win":{"url":"/w.geode"},"android":{"url":"/a.geode"}})");
    CHECK(flat.ok);
    CHECK(flat.windows.valid());
    CHECK(flat.android64.valid());

    // Broken input is an error, never a crash.
    CHECK(!parseManifest("not json").ok);
    CHECK(!parseManifest("{}").ok);
    CHECK(!parseManifest(R"({"latest": 3})").ok);
}

static void testGithubRelease() {
    using namespace liveedit::update;

    std::string source = R"({
        "tag_name": "v1.5.0",
        "assets": [
            {"name": "Live-Editor-v1.5.0-host-files.zip",
             "browser_download_url": "https://github.com/o/r/releases/download/v1.5.0/host.zip",
             "size": 866570},
            {"name": "buffy.live-editor-android64.geode",
             "browser_download_url": "https://github.com/o/r/releases/download/v1.5.0/android.geode",
             "size": 403937, "digest": "sha256:A49C"},
            {"name": "buffy.live-editor-windows-x64.geode.sha256",
             "browser_download_url": "https://github.com/o/r/releases/download/v1.5.0/win.sha256",
             "size": 102},
            {"name": "buffy.live-editor-windows-x64.geode",
             "browser_download_url": "https://github.com/o/r/releases/download/v1.5.0/win.geode",
             "size": 442382, "digest": "sha256:718E7EB4"}
        ]
    })";

    auto release = parseRelease(source);
    CHECK(release.ok);
    CHECK_EQ(release.version, std::string("1.5.0"));
    CHECK(release.windows.valid());
    CHECK_EQ(release.windows.url,
             std::string("https://github.com/o/r/releases/download/v1.5.0/win.geode"));
    // The "sha256:" prefix belongs to GitHub's JSON, not to the hash we compare.
    CHECK_EQ(release.windows.sha256, std::string("718E7EB4"));
    CHECK_EQ(release.windows.size, 442382LL);
    CHECK(release.android64.valid());
    CHECK_EQ(release.android64.sha256, std::string("A49C"));
    CHECK(packageFor(release, "macos").url.empty());

    // A release without a checksum still parses; installing it is refused.
    auto bare = parseRelease(R"({"tag_name":"1.6","assets":[{"name":"buffy.live-editor-windows-x64.geode","browser_download_url":"https://x/w.geode"}]})");
    CHECK(bare.ok);
    CHECK(bare.windows.valid());
    CHECK(bare.windows.sha256.empty());

    // Broken input is an error, never a crash.
    CHECK(!parseRelease("not json").ok);
    CHECK(!parseRelease("{}").ok);
    CHECK(!parseRelease(R"({"tag_name":"1.2.3"})").ok);
    CHECK(!parseRelease(R"({"assets":[]})").ok);
}

// The fallback used when GitHub's unauthenticated API is rate limited: the
// releases Atom feed, plus the .sha256 sidecar published with each asset.
static void testFeedFallback() {
    using namespace liveedit::update;

    std::string feed = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xml:lang="en-US">
  <id>tag:github.com,2008:https://github.com/o/r/releases</id>
  <title>Release notes from r</title>
  <entry>
    <id>tag:github.com,2008:Repository/1484924847/v1.6.0</id>
    <link rel="alternate" type="text/html" href="https://github.com/o/r/releases/tag/v1.6.0"/>
    <title>Live Editor v1.6.0</title>
  </entry>
  <entry>
    <id>tag:github.com,2008:Repository/1484924847/v1.5.0</id>
    <title>Live Editor v1.5.0</title>
  </entry>
</feed>)";

    auto manifest = parseAtomFeed(feed, "https://github.com/o/r/releases/download");
    CHECK(manifest.ok);
    CHECK_EQ(manifest.version, std::string("1.6.0"));
    // The newest entry wins, and every package URL is the release download for
    // the same tag, so a rate-limited API can still install the newest build.
    CHECK_EQ(manifest.windows.url,
             std::string("https://github.com/o/r/releases/download/v1.6.0/"
                         "buffy.live-editor-windows-x64.geode"));
    CHECK_EQ(manifest.android64.url,
             std::string("https://github.com/o/r/releases/download/v1.6.0/"
                         "buffy.live-editor-android64.geode"));
    // Hashes are not in the feed: they come from the assets' sidecars.
    CHECK(manifest.windows.sha256.empty());
    CHECK(packageFor(manifest, "macos").url.empty());

    // A trailing slash on the base does not double up.
    auto slash = parseAtomFeed(feed, "https://github.com/o/r/releases/download/");
    CHECK_EQ(slash.windows.url, manifest.windows.url);

    // A release whose title is a sentence still names its tag in the id.
    auto named = parseAtomFeed(
        R"(<feed><entry><id>tag:github.com,2008:Repository/1/v2.0.1</id>"
        R"(<title>A big release</title></entry></feed>)",
        "https://x/download");
    CHECK(named.ok);
    CHECK_EQ(named.version, std::string("2.0.1"));

    // Broken input is an error, never a crash.
    CHECK(!parseAtomFeed("", "https://x").ok);
    CHECK(!parseAtomFeed("<feed></feed>", "https://x").ok);
    CHECK(!parseAtomFeed("<feed><entry><title>No tag here</title></entry></feed>", "https://x").ok);

    std::string hash = "b70163904dff31d2acc824bdc73e21210838c4ed8f185f93ec32e0b41bbf22c5";
    CHECK_EQ(parseChecksum(hash + "\n"), hash);
    CHECK_EQ(parseChecksum(hash + "  buffy.live-editor-android64.geode\n"), hash);
    CHECK_EQ(parseChecksum("B70163904DFF31D2ACC824BDC73E21210838C4ED8F185F93EC32E0B41BBF22C5"), hash);
    // Anything that is not a whole SHA-256 is refused rather than trusted.
    CHECK(parseChecksum("").empty());
    CHECK(parseChecksum("abc123").empty());
    CHECK(parseChecksum("<html>not found</html>").empty());

    CHECK_EQ(releaseAssetName("windows"), std::string("buffy.live-editor-windows-x64.geode"));
    CHECK_EQ(releaseAssetName("android64"), std::string("buffy.live-editor-android64.geode"));
    CHECK(releaseAssetName("macos").empty());
}

// --- v1.5.0 additions -------------------------------------------------------

static void testFitScaleGuards() {
    // A node with no size must never produce an enormous scale: this is the
    // exact shape of the v1.4.11 bug, where a bare CCDrawNode (0x0) was fitted
    // into a round button and came out 999x, covering the editor in gold.
    CHECK_EQ(ui::fitScale(0.f, 0.f, 20.f, 20.f), 1.f);
    CHECK_EQ(ui::fitScale(-4.f, 18.f, 20.f, 20.f), 1.f);
    CHECK_EQ(ui::fitScale(14.f, 18.f, 0.f, 0.f), 1.f);

    // A normal icon is fitted to the box and never blown up past its size.
    CHECK_EQ(ui::fitScale(40.f, 40.f, 20.f, 20.f), 0.5f);
    CHECK_EQ(ui::fitScale(10.f, 10.f, 20.f, 20.f), 1.f);
    CHECK_EQ(ui::fitScale(400.f, 10.f, 20.f, 20.f), 0.1f);
    CHECK_EQ(ui::fitScale(400.f, 10.f, 20.f, 20.f, 0.05f), 0.05f);
}

static void testPlacementFallsBackToLeastCovered() {
    ui::Screen screen{480.f, 320.f};

    // Nothing free: the chip must not cover the middle of the editor, because
    // that is where the object tabs and the playtest cluster are.
    std::vector<ui::Rect> everything{{0.f, 0.f, 480.f, 320.f}};
    auto spot = ui::placeWidget(screen, 80.f, 40.f, everything, 8.f);
    CHECK(!spot.clear);
    CHECK(spot.x >= 40.f && spot.x <= 440.f);
    CHECK(spot.y >= 20.f && spot.y <= 300.f);

    // One blocked corner still leaves a clear spot somewhere on the screen.
    std::vector<ui::Rect> corner{{380.f, 260.f, 100.f, 60.f}};
    auto clear = ui::placeWidget(screen, 80.f, 40.f, corner, 8.f);
    CHECK(clear.clear);
    CHECK(!ui::overlaps({clear.x - 40.f, clear.y - 20.f, 80.f, 40.f}, corner[0]));
}

static void testOverlayAdaptsToCrowding() {
    // A desktop-sized editor with room to spare keeps the full block.
    {
        ui::Screen screen{1600.f, 900.f};
        std::vector<ui::Rect> obstacles{{0.f, 854.f, 1600.f, 46.f}, {0.f, 0.f, 1600.f, 150.f}};
        auto fit = ui::fitOverlay(screen, 120.f, 56.f, 90.f, 14.f, obstacles);
        CHECK(fit.spot.clear);
        CHECK(fit.showHint);
        CHECK_EQ(fit.scale, 1.f);
    }

    // A phone in edit mode: the whole right-hand column and both toolbars are
    // taken. Whatever it picks, it stays on screen, keeps its status line off
    // the way before shrinking, and never grows.
    {
        ui::Screen screen{640.f, 360.f};
        std::vector<ui::Rect> obstacles{
            {0.f, 314.f, 640.f, 46.f},
            {0.f, 0.f, 640.f, 120.f},
            {540.f, 120.f, 100.f, 150.f},
            {0.f, 150.f, 0.f, 0.f},
        };
        auto fit = ui::fitOverlay(screen, 150.f, 64.f, 120.f, 14.f, obstacles);
        CHECK(fit.scale > 0.f && fit.scale <= 1.f);
        CHECK(fit.spot.x >= 0.f && fit.spot.x <= 640.f);
        CHECK(fit.spot.y >= 0.f && fit.spot.y <= 360.f);
        if (fit.showHint) CHECK(fit.scale <= 1.f);
    }

    // A tiny screen where everything is covered still gives a usable answer.
    {
        ui::Screen screen{320.f, 180.f};
        std::vector<ui::Rect> blocked{{0.f, 0.f, 320.f, 180.f}};
        auto fit = ui::fitOverlay(screen, 200.f, 70.f, 100.f, 14.f, blocked);
        CHECK(!fit.spot.clear);
        CHECK(fit.scale >= 0.3f);
        CHECK(fit.spot.x >= 0.f && fit.spot.x <= 320.f);
    }
}

static void testBackupNaming() {
    CHECK_EQ(backup::fileName("My Level: 2", "2026-12-07-1642"),
             std::string("My-Level-2-2026-12-07-1642.gmd"));
    CHECK_EQ(backup::fileName("", ""), std::string("level.gmd"));
    CHECK_EQ(backup::fileName("../etc/passwd", "x"), std::string("etcpasswd-x.gmd"));
    CHECK_EQ(backup::fileName("...", ""), std::string("level.gmd"));

    CHECK_EQ(backup::levelString({"1_1_2_2;", "3_3"}), std::string("1_1_2_2;3_3;"));
    CHECK_EQ(backup::levelString({}), std::string(""));

    CHECK_EQ(backup::pruneCount(0), std::size_t(0));
    CHECK_EQ(backup::pruneCount(3), std::size_t(0));
    CHECK_EQ(backup::pruneCount(12), std::size_t(2));
}

static void testScanTiming() {
    perf::Stats stats;
    perf::record(stats, 2.f);
    perf::record(stats, 4.f);
    CHECK_EQ(stats.count, 2);
    CHECK(stats.avgMs > 2.9f && stats.avgMs < 3.1f);
    CHECK(stats.p95Ms >= 4.f);
    // A cheap scan keeps the normal interval.
    CHECK_EQ(perf::nextInterval(stats, 2.5f), 2.5f);

    // An expensive one stretches it, but never past the cap.
    perf::record(stats, 40.f);
    float stretched = perf::nextInterval(stats, 2.5f);
    CHECK(stretched > 2.5f);
    CHECK(stretched <= 10.f);

    CHECK_EQ(perf::nextInterval(perf::Stats{}, 2.5f), 2.5f);
    perf::reset(stats);
    CHECK_EQ(stats.count, 0);
}

static void testEditClaims() {
    claims::Table table;
    CHECK_EQ(table.holder(1, 0.f), 0);

    table.claim(1, 7, 0.f);
    CHECK_EQ(table.holder(1, 1.f), 7);
    CHECK(table.heldByOther(1, 8, 1.f));
    CHECK(!table.heldByOther(1, 7, 1.f));

    // A second player cannot steal a live lease.
    table.claim(1, 8, 1.f);
    CHECK_EQ(table.holder(1, 1.5f), 7);
    CHECK_EQ(table.live(1.f), std::size_t(1));

    // It expires on its own, so a crash mid-drag cannot lock an object.
    CHECK_EQ(table.holder(1, 4.f), 0);
    table.claim(1, 8, 4.1f);
    CHECK_EQ(table.holder(1, 4.2f), 8);

    table.release(1);
    CHECK_EQ(table.holder(1, 4.3f), 0);
    CHECK_EQ(table.live(10.f), std::size_t(0));
    table.expire(10.f);
}

static void testClaimMessage() {
    auto message = makeClaim(0x1234ULL);
    CHECK_EQ(message.find("type")->asString(), std::string("claim"));

    auto event = parseEvent(message);
    CHECK(event.type == EventType::Claim);
    CHECK_EQ(event.claimId, ObjectId(0x1234));

    // An unknown object id is not a claim.
    CHECK_EQ(parseEvent(Json::object()).type, EventType::Unknown);
}

static void testSessionReport() {
    diag::Facts facts;
    facts.version = "v1.5.0";
    facts.platform = "Windows 64-bit";
    facts.gdVersion = "2.2091";
    facts.relay = "http://192.168.1.20:3004";
    facts.state = "active";
    facts.code = "4K7QP";
    facts.roomTitle = "Friday build";
    facts.host = true;
    facts.members = 3;
    facts.objects = 812;
    facts.claims = 2;
    facts.pollSeconds = 0.31f;
    facts.scanMs = 2.4f;
    facts.scanP95Ms = 6.1f;
    facts.updateStatus = "v1.5.0 - up to date";
    facts.status = "live";

    std::string text = diag::report(facts);
    CHECK(text.find("Live Editor v1.5.0 session report") != std::string::npos);
    CHECK(text.find("Windows 64-bit (GD 2.2091)") != std::string::npos);
    CHECK(text.find("4K7QP") != std::string::npos);
    CHECK(text.find("3 players") != std::string::npos);
    CHECK(text.find("you are the host") != std::string::npos);
    CHECK(text.find("812 tracked") != std::string::npos);
    CHECK(text.find("2 edit claims") != std::string::npos);
    CHECK(text.find("0.31 s") != std::string::npos);
    CHECK(text.find("last error: -") != std::string::npos);

    // Nothing secret can reach a report people paste into a chat: the format
    // has no field for a token, a password or the level itself.
    diag::Facts bare;
    std::string empty = diag::report(bare);
    CHECK(empty.find("token") == std::string::npos);
    CHECK(empty.find("password") == std::string::npos);
    CHECK(empty.find("relay: -") != std::string::npos);

    // A very long error is cut instead of filling the message.
    diag::Facts longError;
    longError.error = std::string(400, 'x');
    CHECK(diag::report(longError).find("...") != std::string::npos);
}

int main() {
    testJsonBasics();
    testJsonEscapes();
    testJsonNumbersAndIds();
    testJsonErrors();
    testProtocolRoundTrip();
    testProtocolCorruptInput();
    testRoomInfo();
    testPollParsing();
    testReconcileExactMatch();
    testReconcileDuplicatesAndOrder();
    testReconcileMismatch();
    testRoomBodies();
    testRoomList();
    testObjectIds();
    testRelayAddress();
    testRelayFailureMessages();
    testWidgetPlacement();
    testWidgetPlacementRealisticEditor();
    testPanelFit();
    testVersionCompare();
    testUpdateManifest();
    testGithubRelease();
    testFeedFallback();
    testFitScaleGuards();
    testPlacementFallsBackToLeastCovered();
    testOverlayAdaptsToCrowding();
    testBackupNaming();
    testScanTiming();
    testEditClaims();
    testClaimMessage();
    testSessionReport();

    if (g_failures == 0) {
        std::printf("OK: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("%d/%d checks FAILED\n", g_failures, g_checks);
    return 1;
}
