// Fixed capacities of the controller model. Everything is a compile-time constant: the model never allocates.
// Text lengths are characters; the buffers have one more byte for the NUL.
#pragma once

#include <stdint.h>

#include "link/StcProtocolGen.h"

namespace stc {

// Global state
constexpr uint16_t kMaxTracks = 128;
constexpr uint16_t kTrackNameLen = 12;
constexpr uint16_t kMaxInstruments = 256;
constexpr uint16_t kInstrumentNameLen = 22;
constexpr uint16_t kMaxPatterns = 256;
constexpr uint16_t kPatternNameLen = 20;
constexpr uint16_t kMaxFx = 48;
constexpr uint16_t kFxNameLen = 24;
constexpr uint16_t kMaxSongSlots = 1024;
constexpr uint16_t kMaxMeterTracks = 64;
constexpr uint16_t kProjectNameLen = kProjectName;  // 40
constexpr uint16_t kScreenCount = 13;  // Screen::STANDBY .. Screen::DEVICE

// Pattern window
constexpr uint16_t kWindowTracks = kTrackWindow;  // 16
constexpr uint16_t kWindowRows = kMaxRows;        // 256
constexpr uint16_t kMaxCellWritesPerMessage = (kMaxPayload - 3) / kCellWriteSize;  // 120

// Page
constexpr uint16_t kTitleLen = 40;
constexpr uint16_t kSlotTextLen = kSlotText;  // 24
constexpr uint16_t kMaxOptions = kMaxOptionsPerPage;  // 128, shared by all slots of a page
constexpr uint16_t kMaxSlotOptions = kMaxOptionsPerSlot;  // 32 per slot
constexpr uint16_t kOptionLen = kOptionText;  // 24
constexpr uint16_t kMaxLists = 4;
constexpr uint16_t kListTitleLen = kListTitle;  // 40
constexpr uint16_t kListWindowItems = kListWindow;  // 48
constexpr uint16_t kListItemTextLen = kListItemText;    // 40
constexpr uint16_t kListItemRightLen = kListItemRight;  // 14
constexpr uint16_t kMaxMarkers = 64;
constexpr uint16_t kPageTextLen = kPageText;  // 255 per field (text, text2)

// Overlays
constexpr uint16_t kToastLen = kToastText;          // 120
constexpr uint16_t kDialogTitleLen = kDialogTitle;  // 40
constexpr uint16_t kDialogTextLen = kDialogText;    // 200
constexpr uint16_t kMaxDialogButtons = 8;
constexpr uint16_t kButtonLabelLen = kButtonLabel;  // 20 (dialog and text-input buttons)
constexpr uint16_t kTextInputTitleLen = kTextInputTitle;  // 40
constexpr uint16_t kTextInputLen = kTextInputMax;  // 64: longest text the keyboard edits (TEXT_INPUT.maxLen is clamped to it)

// Scales (SCALES, PROTOCOL.md section 9)
constexpr uint16_t kMaxScaleNames = kMaxScales;  // 64
constexpr uint16_t kScaleNameLen = kScaleName;   // 16

// The device keeps at least what the host may send (protocol.json limits; PROTOCOL.md section 9, "Text limits"
// and "More text limits"). The capacities above are the generated limits; these asserts keep it so.
static_assert(kProjectNameLen >= kProjectName, "project name");
static_assert(kSlotTextLen >= kSlotText && kOptionLen >= kOptionText, "slot / option text");
static_assert(kMaxSlotOptions >= kMaxOptionsPerSlot && kMaxOptions >= kMaxOptionsPerPage, "options");
static_assert(kListTitleLen >= kListTitle, "list title");
static_assert(kListItemTextLen >= kListItemText && kListItemRightLen >= kListItemRight, "list items");
static_assert(kPageTextLen >= kPageText, "page text");
static_assert(kToastLen >= kToastText, "toast");
static_assert(kDialogTitleLen >= kDialogTitle && kDialogTextLen >= kDialogText, "dialog");
static_assert(kButtonLabelLen >= kButtonLabel, "button label");
static_assert(kTextInputTitleLen >= kTextInputTitle && kTextInputLen >= kTextInputMax, "text input");
static_assert(kMaxScaleNames >= kMaxScales && kScaleNameLen >= kScaleName, "scales");

// Timing
constexpr uint32_t kCursorIntervalMs = 34;      // CURSOR at most 30 per second
constexpr uint32_t kListSelectIntervalMs = 50;  // LIST_SELECT at most 20 per second
constexpr uint32_t kLocalMoveGuardMs = 300;     // host CURSOR_SET / list selection ignored this long after a local move
constexpr uint32_t kNextAtEndInviteMs = 1000;   // after TRACK_OP NEXT_AT_END: a CURSOR_SET onto the next track passes

}  // namespace stc
