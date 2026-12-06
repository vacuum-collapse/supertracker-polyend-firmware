#include "SongTimer.h"

#include "app/Host.h"
#include "ui/TitleBar.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

static constexpr uint32_t kRefreshMs = 50; // stock: 100 ms; the playhead row changes up to 30 times per second

void SongTimer::format(char* out, uint32_t size)
{
    StcModel& m = hostModel();
    const TransportState& t = m.transport;

    const char* state = "\x18\x19"; // stopped
    uint16_t patternId = m.project.activePattern;
    uint32_t row = 0;

    if (t.valid && (t.flags & TransportFlags::PLAYING))
    {
        state = (t.flags & TransportFlags::SONG_MODE) ? "\x1A\x1B" : "\x1C\x1D";
        patternId = t.patternId;
        row = t.row;
    }
    else
    {
        const CursorState& c = m.out.lastCursor();
        if (m.out.hasLocalCursorMove() && c.patternId == patternId)
        {
            row = c.row;
        }
    }

    int index = m.patternIndexById(patternId);
    int number = index >= 0 ? index + 1 : 0;

    uint32_t tenths = t.valid ? t.seconds10 : 0;
    uint32_t seconds = tenths / 10;
    uint32_t minutes = seconds / 60;
    seconds %= 60;

    snprintf(out, size, "%3im:%02is %2s P%i.%03i", (int)minutes, (int)seconds, state, number, (int)row);
}

void SongTimer::update(TitleBar& titleBar, bool session, uint32_t nowMs)
{
    if (!force && (uint32_t)(nowMs - lastMs) < kRefreshMs)
    {
        return;
    }
    lastMs = nowMs;
    force = false;

    char now[kTextSize];
    if (session)
    {
        format(now, sizeof(now));
    }
    else
    {
        now[0] = 0;
    }

    // a module may have written the centre (start() clears it): compare with what the label shows
    if (strcmp(now, titleBar.getCentreText()) != 0)
    {
        titleBar.setCentreText(now);
    }
    strcpy(text, now);
}

} // namespace stc
