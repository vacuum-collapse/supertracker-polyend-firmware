#ifndef CONTROLLER_UI_COMMON_PADNOTES_H_
#define CONTROLLER_UI_COMMON_PADNOTES_H_

#include <stdint.h>

namespace stc
{

class InputProcessor;

// Default pad handling for screens whose pads only audition notes (stock: every screen but Pattern edit mode,
// the keyboard and value popups):
//
//   start():  PadNotes::install(ip);   // pad handler + LEDs
//   update(): PadNotes::update();      // repaints the back layer when the host's PAD_MAP changes
//   stop():   PadNotes::releaseAll();  // NOTE off for pads still held (optional: the Interface clears handlers)
//
// Press = NOTE on (velocity 100, the pad map's note, cursor track, current instrument), release = NOTE off with
// the note sent at the press; pads mapped to 0xFF send nothing. The pressed pad lights its front layer; the back
// layer shows PAD_MAP.leds (0..31, scaled by the pad brightness of the Device screen).
// A module that wants to do more on a pad can register its own handler and call PadNotes::onPad() from it.
namespace PadNotes
{
void install(InputProcessor* ip);
void update();
void onPad(uint8_t pad, uint8_t state, int16_t velocity);
void releaseAll();
// the back layer is repainted on the next update() (the Interface calls it after an overlay used the pads)
void invalidate();
} // namespace PadNotes

} // namespace stc

#endif /* CONTROLLER_UI_COMMON_PADNOTES_H_ */
