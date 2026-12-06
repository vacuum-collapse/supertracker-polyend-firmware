#include "PadNotes.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "ui/InputProcessor.h"
#include "ui/InterfaceDefs.h"

#include "mtPadsBacklight.h"

#include <string.h>

namespace stc
{
namespace PadNotes
{

static constexpr uint8_t kNoNote = 0xFF;
static constexpr uint8_t kVelocity = 100; // PROTOCOL.md section 6: pads have no velocity, 100 is sent

static uint8_t heldNote[interfacePadsCount]; // note sent at the press, kNoNote = not held
static uint8_t paintedLeds[interfacePadsCount];
static uint8_t paintedLevel = 0;
static bool painted = false;

static void paintBackLayer()
{
    StcModel& m = hostModel();
    uint8_t front = deviceSettings.padsLightFront();
    for (uint8_t pad = 0; pad < interfacePadsCount; pad++)
    {
        uint8_t level = m.padMap.valid ? m.padMap.leds[pad] : 0;
        if (level > 31)
        {
            level = 31;
        }
        uint8_t scaled = (uint8_t)((level * front + 15) / 31);
        if (level > 0 && scaled == 0)
        {
            scaled = 1;
        }
        padsBacklight.setBackLayer(scaled > 0 ? 1 : 0, scaled, pad);
        paintedLeds[pad] = level;
    }
    paintedLevel = front;
    painted = true;
}

static void functPads(uint8_t pad, uint8_t state, int16_t velocity)
{
    onPad(pad, state, velocity);
}

void install(InputProcessor* ip)
{
    memset(heldNote, kNoNote, sizeof(heldNote));
    padsBacklight.clearGlobalPads(1, 1, 1);
    painted = false;
    paintBackLayer();
    if (ip != nullptr)
    {
        ip->setPadsGlobal(functPads);
    }
}

void update()
{
    StcModel& m = hostModel();
    if (!painted || paintedLevel != deviceSettings.padsLightFront())
    {
        paintBackLayer();
        return;
    }
    for (uint8_t pad = 0; pad < interfacePadsCount; pad++)
    {
        uint8_t level = m.padMap.valid ? m.padMap.leds[pad] : 0;
        if (level > 31)
        {
            level = 31;
        }
        if (level != paintedLeds[pad])
        {
            paintBackLayer();
            return;
        }
    }
}

void invalidate()
{
    painted = false;
}

void onPad(uint8_t pad, uint8_t state, int16_t velocity)
{
    (void)velocity;
    if (pad >= interfacePadsCount)
    {
        return;
    }
    StcModel& m = hostModel();

    if (state == padPress)
    {
        padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), pad);
        uint8_t note = m.padMap.valid ? m.padMap.notes[pad] : kNoNote;
        if (note == kNoNote || note > 127)
        {
            heldNote[pad] = kNoNote;
            return;
        }
        heldNote[pad] = note;
        m.out.sendNote(1, pad, note, kVelocity, 0xFFFF, 0xFFFF);
    }
    else if (state == padRelease)
    {
        padsBacklight.setFrontLayer(0, 0, pad);
        if (heldNote[pad] != kNoNote)
        {
            m.out.sendNote(0, pad, heldNote[pad], 0, 0xFFFF, 0xFFFF);
            heldNote[pad] = kNoNote;
        }
    }
}

void releaseAll()
{
    for (uint8_t pad = 0; pad < interfacePadsCount; pad++)
    {
        if (heldNote[pad] != kNoNote)
        {
            onPad(pad, padRelease, 0);
        }
    }
}

} // namespace PadNotes
} // namespace stc
