#ifndef CONTROLLER_APP_HOST_H_
#define CONTROLLER_APP_HOST_H_

// What a screen uses to talk to SuperTracker: the model (caches + senders, model/StcModel.h), the link
// (session state, counters) and the link's millisecond clock. The objects are created and driven by
// HostLinkGlue (app/HostLinkGlue.cpp); screens only read the model and call its senders.
//
//   #include "app/Host.h"
//   stc::StcModel& m = stc::hostModel();
//   if (m.takeDirty(stc::Dirty::PATTERN_WINDOW)) redrawAll();
//   m.out.sendTransportOp(...);
//
// Rules (core/controller/README.md, "What a screen may assume"):
// - While a session screen (anything but Standby / Device) is shown, a session is active and the model is
//   synced (the whole initial burst arrived). The Interface returns to Standby before that stops being true.
// - SCREEN is sent by the Interface (HostLinkGlue::screenEntered) when a screen opens or its key is pressed
//   again. Modules never call model.enterScreen() themselves.
// - Dirty::SESSION and Dirty::SCREEN_SET are consumed by HostLinkGlue; every other bit belongs to the screen on show.
// - The first SCREEN of a session is followed by VIEW_PATTERN(active pattern, tracks 0..15); the Pattern
//   screen calls model.viewPattern() again only to show other tracks or another pattern.

#include <stdint.h>

#include "model/StcModel.h"

namespace stc
{

StcModel& hostModel();
StcLink& hostLink();
uint32_t hostNowMs(); // the link's clock (Timer::millis)

} // namespace stc

#endif /* CONTROLLER_APP_HOST_H_ */
