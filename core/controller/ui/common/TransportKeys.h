#ifndef CONTROLLER_UI_COMMON_TRANSPORTKEYS_H_
#define CONTROLLER_UI_COMMON_TRANSPORTKEYS_H_

#include <stdint.h>

namespace stc
{

class InputProcessor;

// Default Play key of every screen except Pattern and Song (stock functPlayAction of the instrument editor,
// sample screens, file, ...; STOCK_UI_REFERENCE A.3):
//   stopped:  Play = TRANSPORT_OP PLAY_PATTERN -1 (from the host's cursor row), Shift + Play = PLAY_SONG from the selected slot (-1)
//   playing:  Play (with or without Shift) = STOP
//
//   start():  TransportKeys::install(ip);           // binds the Play key (press)
//   or, from a module's own Play handler:  TransportKeys::onPlay(ui->isShiftPressed());
namespace TransportKeys
{
void install(InputProcessor* ip);
void onPlay(bool shift);
} // namespace TransportKeys

} // namespace stc

#endif /* CONTROLLER_UI_COMMON_TRANSPORTKEYS_H_ */
