#include "model/StcMiniKeys.h"

namespace stc {

namespace {

// the Original's button ids (ui/InterfaceDefs.h; the values are the protocol's Key)
constexpr uint8_t kParams = 8, kPerform = 9, kFile = 10, kConfig = 11, kMaster = 12, kSampleLoad = 13;
constexpr uint8_t kSamplePlay = 14, kSong = 17, kPattern = 22, kUp = 26, kShift = 29, kLeft = 30, kDown = 31;
constexpr uint8_t kRight = 32, kOriginalButtons = 33;

constexpr uint8_t kPlain[5] = {kPattern, kParams, kSamplePlay, kMaster, kConfig};
constexpr uint8_t kShifted[5] = {kSong, kSampleLoad, kFile, kPerform, kConfig};

constexpr MiniKeyEvent kNothing{MiniKeyEvent::kNone, 0, 0, 0};

bool isArrow(uint8_t key) { return key == kUp || key == kDown || key == kLeft || key == kRight; }

}  // namespace

MiniKeyEvent MiniKeys::translate(uint8_t key, uint8_t state) {
    if (state > 2) return kNothing;

    // the arrow keys and the middle key: one at a time
    if (isArrow(key) || key == kMiddle) {
        if (nav_ != kNoKey && nav_ != key) return kNothing;
        if (state == 1) nav_ = key;
        if (state == 0) {
            if (nav_ != key) return kNothing;  // the release of a key that was not followed
            nav_ = kNoKey;
        }
        if (key == kMiddle) return kNothing;
        return MiniKeyEvent{MiniKeyEvent::kButton, key, state, 0};
    }

    if (key < kOriginalButtons) {
        if (key == kShift) {
            if (state == 1) shift_ = true;
            if (state == 0) shift_ = false;
        }
        return MiniKeyEvent{MiniKeyEvent::kButton, key, state, 0};
    }

    if ((key >= kFn1 && key <= kFn4) || key == kMenu) {
        const uint8_t i = key == kMenu ? 4 : static_cast<uint8_t>(key - kFn1);
        if (state == 1) held_[i] = shift_ ? kShifted[i] : kPlain[i];
        const uint8_t as = held_[i];
        if (as == kNoKey) return kNothing;  // hold / release without a press
        if (state == 0) held_[i] = kNoKey;
        return MiniKeyEvent{MiniKeyEvent::kButton, as, state, 0};
    }

    if (key >= kPlus10 && key <= kMinus10) {
        if (state == 0) return kNothing;
        static constexpr int16_t kSteps[4] = {10, 1, -1, -10};
        return MiniKeyEvent{MiniKeyEvent::kJog, 0, 0, kSteps[key - kPlus10]};
    }

    return kNothing;  // Game, unknown ids
}

}  // namespace stc
