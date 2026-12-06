#ifndef CONTROLLER_UI_SCREENIDS_H_
#define CONTROLLER_UI_SCREENIDS_H_

#include <stdint.h>

namespace stc
{

// Screens of the controller. The values are the protocol's enum Screen (docs/polyend/protocol.json); once the
// generated link constants exist (core/controller/link), they must be checked against these.
enum class ScreenId : uint8_t
{
    standby = 0,
    pattern = 1,
    song = 2,
    instrument = 3,
    samplePlayback = 4,
    sampleEditor = 5,
    sampleLoader = 6,
    sampleRecorder = 7,
    file = 8,
    master = 9,
    config = 10,
    plugin = 11,
    device = 12,

    count
};

static constexpr uint8_t kScreenIdCount = (uint8_t)ScreenId::count;

// Module start/reselect options: the low byte is the ScreenId, the flags above it say how the screen was opened.
// The flags have the meaning of the protocol's SCREEN.flags (bit 0 = key of the screen on show pressed again,
// bit 1 = Shift held), shifted up by 8.
namespace ModuleOptions
{
static constexpr uint32_t kScreenMask = 0xFF;
static constexpr uint32_t kAgain = 1u << 8;   // module key of the screen already on show pressed again
static constexpr uint32_t kShift = 1u << 9;   // Shift was held on the module key
static constexpr uint32_t kSession = 1u << 10; // opened by the start of a host session

inline ScreenId screen(uint32_t options)
{
    return (ScreenId)(options & kScreenMask);
}
inline uint8_t screenFlags(uint32_t options)
{
    return (uint8_t)((options >> 8) & 0x03);
}
} // namespace ModuleOptions

const char* screenName(ScreenId screen); // stock-style title, e.g. "Sample Playback"

} // namespace stc

#endif /* CONTROLLER_UI_SCREENIDS_H_ */
