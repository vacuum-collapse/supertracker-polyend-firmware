#ifndef CONTROLLER_UI_OVERLAYS_SONGTIMER_H_
#define CONTROLLER_UI_OVERLAYS_SONGTIMER_H_

#include <stdint.h>

namespace stc
{

class TitleBar;

// The stock song timer (core/interface/core/songTimer.cpp) in the title bar centre (x 280), on every screen,
// driven from the model: "%3im:%02is %2s P%i.%03i" = elapsed time (TRANSPORT.seconds10), the state glyph pair
// (\x18\x19 stopped, \x1C\x1D pattern, \x1A\x1B song; font 17 bold has them), P<pattern number>.<row> with the
// pattern number = index + 1 in PATTERNS. Row: the playhead while playing, the Pattern screen's last reported
// cursor row when stopped (0 if it reported none for the active pattern).
// The Interface calls update() every pass; the label is redrawn only when the text changes. Without a session
// the centre is empty.
class SongTimer
{
  public:
    void update(TitleBar& titleBar, bool session, uint32_t nowMs);
    void invalidate() { lastMs = 0; force = true; }

    // the text for the model's state (buffer of at least kTextSize); exposed for tests and modules
    static void format(char* text, uint32_t size);
    static constexpr uint32_t kTextSize = 40;

  private:
    uint32_t lastMs = 0;
    bool force = true;
    char text[kTextSize] = { 0 };
};

} // namespace stc

#endif /* CONTROLLER_UI_OVERLAYS_SONGTIMER_H_ */
