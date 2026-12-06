#include "ModuleBase.h"

namespace stc
{

InputProcessor* ModuleBase::ip = nullptr;
Interface* ModuleBase::ui = nullptr;
TitleBar* ModuleBase::titleBar = nullptr;
Platform* ModuleBase::platform = nullptr;

const char* screenName(ScreenId screen)
{
    switch (screen)
    {
        case ScreenId::standby: return "Standby";
        case ScreenId::pattern: return "Pattern";
        case ScreenId::song: return "Song";
        case ScreenId::instrument: return "Instrument Parameters";
        case ScreenId::samplePlayback: return "Sample Playback";
        case ScreenId::sampleEditor: return "Sample Editor";
        case ScreenId::sampleLoader: return "Sample Loader";
        case ScreenId::sampleRecorder: return "Sample Recorder";
        case ScreenId::file: return "File";
        case ScreenId::master: return "Master";
        case ScreenId::config: return "Config";
        case ScreenId::plugin: return "Plug-ins";
        case ScreenId::device: return "Device";
        default: return "";
    }
}

} // namespace stc
