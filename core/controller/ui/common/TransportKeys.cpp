#include "TransportKeys.h"

#include "app/Host.h"
#include "ui/InputProcessor.h"
#include "ui/Interface.h"

namespace stc
{
namespace TransportKeys
{

static void functPlay()
{
    onPlay(controllerUi.isShiftPressed());
}

void install(InputProcessor* ip)
{
    if (ip != nullptr)
    {
        ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    }
}

void onPlay(bool shift)
{
    StcModel& m = hostModel();
    if (m.transport.flags & TransportFlags::PLAYING)
    {
        m.out.sendTransportOp(TransportOp::STOP);
    }
    else if (shift)
    {
        m.out.sendTransportOp(TransportOp::PLAY_SONG, -1);
    }
    else
    {
        m.out.sendTransportOp(TransportOp::PLAY_PATTERN, -1); // -1: from the host's cursor row (0.1.1)
    }
}

} // namespace TransportKeys
} // namespace stc
