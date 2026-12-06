// The Tracker Mini's keys as the controller's inputs. The Mini has no module keys (Pattern, Song, ...), no jog
// wheel and no pads; it has four function keys, a menu key, four value keys (+10, +1, -1, -10) and a key in the
// middle of the arrow keys (ids 33..43 of Tracker CE's core/interface/core/interfaceDefs.h, key table in
// platforms/imx/source/ButtonsImpl.cpp). This turns them into the Original's inputs, which is all the screens know:
//
//   Fn1  Pattern          Shift + Fn1  Song
//   Fn2  Instrument       Shift + Fn2  Sample Loader
//   Fn3  Sample Playback  Shift + Fn3  File
//   Fn4  Master           Shift + Fn4  Plug-ins (the Original's Perform key)
//   Menu Config           Shift + Menu Device screen (the Original's Shift + Config)
//   +10 / +1 / -1 / -10   the jog wheel by that many steps, on press and on every hold event
//   middle key, Game      not used
//
// A function key keeps the key it was pressed as until it is released (Shift may be let go first), so Fn1 works
// as the held Pattern key of the pattern views. Of the arrow keys and the middle key only one is followed at a
// time, as Tracker CE's Mini interface does (interfaceInputs.cpp): they are one rocker.
// Pure: no platform or display state; the native tests cover it (controller/tests/native/test_minikeys.cpp).
#pragma once

#include <stdint.h>

namespace stc {

struct MiniKeyEvent {
    enum Kind : uint8_t { kNone, kButton, kJog };
    Kind kind;
    uint8_t button;  // kButton: the Original's button id (ui/InterfaceDefs.h)
    uint8_t state;   // kButton: 0 release, 1 press, 2 hold
    int16_t jog;     // kJog: steps
};

class MiniKeys {
public:
    // key: the Mini's button id (0..43), state: 0 release, 1 press, 2 hold
    MiniKeyEvent translate(uint8_t key, uint8_t state);

    static constexpr uint8_t kMiddle = 33, kMenu = 34, kFn1 = 35, kFn4 = 38;
    static constexpr uint8_t kPlus10 = 39, kPlus1 = 40, kMinus1 = 41, kMinus10 = 42, kGame = 43;

private:
    static constexpr uint8_t kNoKey = 0xFF;
    bool shift_ = false;
    uint8_t held_[5] = {kNoKey, kNoKey, kNoKey, kNoKey, kNoKey};  // Fn1..Fn4, Menu: the key each was pressed as
    uint8_t nav_ = kNoKey;                                        // the arrow / middle key being followed
};

}  // namespace stc
