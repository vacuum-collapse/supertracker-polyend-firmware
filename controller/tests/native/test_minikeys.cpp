// Tests of model/StcMiniKeys (the Tracker Mini's keys as the Original's inputs) and of the per-device firmware
// file names (model/StcDevice.h, FileReceiver::validName).
#include "TestMain.h"
#include "model/StcDevice.h"
#include "model/StcFileReceiver.h"
#include "model/StcMiniKeys.h"

using namespace stc;

namespace {

constexpr uint8_t kRelease = 0, kPress = 1, kHold = 2;
// the Original's ids (protocol Key)
constexpr uint8_t kParams = 8, kPerform = 9, kFile = 10, kConfig = 11, kMaster = 12, kSampleLoad = 13;
constexpr uint8_t kSamplePlay = 14, kSong = 17, kNote = 18, kPattern = 22, kPlay = 23, kUp = 26, kShift = 29;
constexpr uint8_t kLeft = 30, kDown = 31, kRight = 32;

bool isButton(const MiniKeyEvent& e, uint8_t button, uint8_t state) {
    return e.kind == MiniKeyEvent::kButton && e.button == button && e.state == state;
}
bool isJog(const MiniKeyEvent& e, int16_t steps) { return e.kind == MiniKeyEvent::kJog && e.jog == steps; }
bool isNone(const MiniKeyEvent& e) { return e.kind == MiniKeyEvent::kNone; }

}  // namespace

TEST(minikeys_shared_keys_pass) {
    MiniKeys k;
    // the keys both devices have keep their ids: screen keys, column keys, Play, Rec, Copy, Insert, Delete, Shift
    for (uint8_t key : {0, 1, 7, 18, 19, 20, 21, 23, 24, 25, 27, 28}) {
        CHECK(isButton(k.translate(key, kPress), key, kPress));
        CHECK(isButton(k.translate(key, kHold), key, kHold));
        CHECK(isButton(k.translate(key, kRelease), key, kRelease));
    }
    CHECK(isButton(k.translate(kShift, kPress), kShift, kPress));
    CHECK(isButton(k.translate(kShift, kRelease), kShift, kRelease));
    // unknown states and ids
    CHECK(isNone(k.translate(kPlay, 3)));
    CHECK(isNone(k.translate(MiniKeys::kGame, kPress)));
    CHECK(isNone(k.translate(60, kPress)));
}

TEST(minikeys_function_keys) {
    MiniKeys k;
    const uint8_t plain[4] = {kPattern, kParams, kSamplePlay, kMaster};
    const uint8_t shifted[4] = {kSong, kSampleLoad, kFile, kPerform};
    for (uint8_t i = 0; i < 4; ++i) {
        uint8_t fn = static_cast<uint8_t>(MiniKeys::kFn1 + i);
        CHECK(isButton(k.translate(fn, kPress), plain[i], kPress));
        CHECK(isButton(k.translate(fn, kHold), plain[i], kHold));
        CHECK(isButton(k.translate(fn, kRelease), plain[i], kRelease));
    }
    k.translate(kShift, kPress);
    for (uint8_t i = 0; i < 4; ++i) {
        uint8_t fn = static_cast<uint8_t>(MiniKeys::kFn1 + i);
        CHECK(isButton(k.translate(fn, kPress), shifted[i], kPress));
        CHECK(isButton(k.translate(fn, kRelease), shifted[i], kRelease));
    }
    // Shift let go before the function key: the release is still that of the key it was pressed as
    CHECK(isButton(k.translate(MiniKeys::kFn1, kPress), kSong, kPress));
    k.translate(kShift, kRelease);
    CHECK(isButton(k.translate(MiniKeys::kFn1, kHold), kSong, kHold));
    CHECK(isButton(k.translate(MiniKeys::kFn1, kRelease), kSong, kRelease));
    // and the other way round: pressed plain, Shift added later
    CHECK(isButton(k.translate(MiniKeys::kFn1, kPress), kPattern, kPress));
    k.translate(kShift, kPress);
    CHECK(isButton(k.translate(MiniKeys::kFn1, kRelease), kPattern, kRelease));
    k.translate(kShift, kRelease);
    // a release or hold without a press gives nothing
    CHECK(isNone(k.translate(MiniKeys::kFn4, kRelease)));
    CHECK(isNone(k.translate(MiniKeys::kFn4, kHold)));
    // Menu is Config with and without Shift (the Interface opens the Device screen for Shift + Config)
    CHECK(isButton(k.translate(MiniKeys::kMenu, kPress), kConfig, kPress));
    CHECK(isButton(k.translate(MiniKeys::kMenu, kRelease), kConfig, kRelease));
    k.translate(kShift, kPress);
    CHECK(isButton(k.translate(MiniKeys::kMenu, kPress), kConfig, kPress));
    CHECK(isButton(k.translate(MiniKeys::kMenu, kRelease), kConfig, kRelease));
}

TEST(minikeys_pattern_modifier) {
    // Fn1 held + Note: the held Pattern key with a column key, as the pattern views need it
    MiniKeys k;
    CHECK(isButton(k.translate(MiniKeys::kFn1, kPress), kPattern, kPress));
    CHECK(isButton(k.translate(kNote, kPress), kNote, kPress));
    CHECK(isButton(k.translate(kNote, kRelease), kNote, kRelease));
    CHECK(isButton(k.translate(MiniKeys::kFn1, kRelease), kPattern, kRelease));
}

TEST(minikeys_value_keys_are_the_jog) {
    MiniKeys k;
    CHECK(isJog(k.translate(MiniKeys::kPlus10, kPress), 10));
    CHECK(isJog(k.translate(MiniKeys::kPlus1, kPress), 1));
    CHECK(isJog(k.translate(MiniKeys::kMinus1, kPress), -1));
    CHECK(isJog(k.translate(MiniKeys::kMinus10, kPress), -10));
    CHECK(isJog(k.translate(MiniKeys::kPlus1, kHold), 1));
    CHECK(isNone(k.translate(MiniKeys::kPlus1, kRelease)));
    // with Shift held too: the Interface takes Shift for the jog acceleration
    k.translate(kShift, kPress);
    CHECK(isJog(k.translate(MiniKeys::kMinus10, kPress), -10));
}

TEST(minikeys_one_arrow_at_a_time) {
    MiniKeys k;
    CHECK(isButton(k.translate(kUp, kPress), kUp, kPress));
    // another arrow while Up is down: ignored, press and release
    CHECK(isNone(k.translate(kRight, kPress)));
    CHECK(isNone(k.translate(kRight, kHold)));
    CHECK(isNone(k.translate(kRight, kRelease)));
    CHECK(isButton(k.translate(kUp, kHold), kUp, kHold));
    CHECK(isButton(k.translate(kUp, kRelease), kUp, kRelease));
    // free again
    CHECK(isButton(k.translate(kLeft, kPress), kLeft, kPress));
    CHECK(isButton(k.translate(kLeft, kRelease), kLeft, kRelease));
    // the middle key takes part in the lock and gives no input itself
    CHECK(isNone(k.translate(MiniKeys::kMiddle, kPress)));
    CHECK(isNone(k.translate(kDown, kPress)));
    CHECK(isNone(k.translate(kDown, kRelease)));
    CHECK(isNone(k.translate(MiniKeys::kMiddle, kRelease)));
    CHECK(isButton(k.translate(kDown, kPress), kDown, kPress));
    CHECK(isButton(k.translate(kDown, kRelease), kDown, kRelease));
    // a release without a press is dropped
    CHECK(isNone(k.translate(kUp, kRelease)));
}

TEST(device_firmware_names) {
    // the native build is the Original
    CHECK(kDevice == Device::original);
    CHECK_STR(kFirmwarePrefix, "PolyendTrac");
    CHECK_STR(kDeviceVersionSuffix, "");
    // each device takes its own images only
    CHECK(FileReceiver::validName("PolyendTracker_STC_0.1.8.ptf", "PolyendTrac"));
    CHECK(!FileReceiver::validName("TrackerPlus_STC_0.1.8.ptf", "PolyendTrac"));
    CHECK(!FileReceiver::validName("TrackerMini_STC_0.1.8.ptf", "PolyendTrac"));
    CHECK(FileReceiver::validName("TrackerPlus_STC_0.1.8.ptf", "TrackerPlus"));
    CHECK(FileReceiver::validName("TrackerPlus_CE_1.0.0.ptf", "TrackerPlus"));
    CHECK(!FileReceiver::validName("PolyendTracker_STC_0.1.8.ptf", "TrackerPlus"));
    CHECK(!FileReceiver::validName("TrackerMini_STC_0.1.8.ptf", "TrackerPlus"));
    CHECK(FileReceiver::validName("TrackerMini_STC_0.1.8.ptf", "TrackerMini"));
    CHECK(!FileReceiver::validName("TrackerPlus_STC_0.1.8.ptf", "TrackerMini"));
    CHECK(!FileReceiver::validName("TrackerMini.ptx", "TrackerMini"));
    CHECK(!FileReceiver::validName("TrackerMini_STC_0.1.8.ptf", nullptr));
}
