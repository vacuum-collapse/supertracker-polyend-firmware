// Object sizes on the target: cross-compiled by `make sizes`, then read with arm-none-eabi-nm -S.
// Not part of the firmware (lives in controller/tests).
#include "link/StcLink.h"
#include "model/StcModel.h"
#include "model/StcCardFiles.h"
#include "model/StcProjectReader.h"

stc::StcModel g_sizeof_StcModel;
stc::StcLink g_sizeof_StcLink;
stc::PatternWindow g_sizeof_PatternWindow;
stc::PageState g_sizeof_PageState;
stc::StcOut g_sizeof_StcOut;
stc::ListState g_sizeof_ListState;
stc::WaveState g_sizeof_WaveState;
stc::DialogState g_sizeof_DialogState;
stc::TextInputState g_sizeof_TextInputState;
stc::SongState g_sizeof_SongState;
stc::CobsDecoder g_sizeof_CobsDecoder;
stc::Cell g_sizeof_Cell;
stc::SlotState g_sizeof_SlotState;
stc::ListItemState g_sizeof_ListItemState;
stc::ProjectReaderState g_sizeof_ProjectReaderState;
stc::CardFilesState g_sizeof_CardFilesState;
stc::StcModelBridge g_sizeof_StcModelBridge(&g_sizeof_StcModel);
