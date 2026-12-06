#ifndef CONTROLLER_MODULES_PAGE_PAGELISTCONTROL_H_
#define CONTROLLER_MODULES_PAGE_PAGELISTCONTROL_H_

#include "displayControls.h"

#include <stdint.h>

namespace stc
{

// The rows a PageListControl draws: a window of at most kMaxRows rows of a list that may be much longer (the
// host keeps up to 100,000 items; the module fills the visible rows from the model's 48-item window).
// Texts are pointers (into the model or constant strings) and must stay valid while the control is shown.
struct PageListRows
{
    static constexpr uint8_t kMaxRows = 14;
    static constexpr uint8_t kRowLoading = 0x80; // flag: the item has not arrived yet

    uint8_t rows;     // rows with content (<= lines)
    uint8_t lines;    // rows that fit in the control
    int8_t selected;  // row of the selection, -1 = none
    bool numbered;    // ListFlags::NUMBERED: "n. " before the text
    uint32_t total;   // items in the list (for the scroll bar)
    uint32_t top;     // index of row 0 (for the scroll bar and the numbers)
    const char* text[kMaxRows];
    const char* right[kMaxRows];
    uint8_t flags[kMaxRows]; // ItemFlags | kRowLoading
};

// A list column in the stock look (cList, list.cpp: background, 27 px rows, the selection box in the frame
// colour, the selected text in colour 5, the scroll bar on the right) that draws a window of rows given by the
// module instead of a char** of the whole list, plus what the stock list has no field for: a right-aligned
// second text (ItemFlags::VALUE / file sizes / kinds), dim rows, marked rows (red, as the stock selectTab),
// checked rows (a dot), folders ("/" prefix as the stock Sample Loader names them), playing rows (green) and
// "loading" placeholders. No scroll animation: the module moves the window.
//
// Colours: the stock list tables (activeListColors ...): 0 selection box, 1 selection box while editing,
// 2 scroll bar thumb, 3 background, 4 text, 5 selected text, 6 scroll bar track.
class PageListControl : public cDisplayControl
{
  public:
    PageListControl(strControlProperties* properties = nullptr);
    virtual ~PageListControl() {}
    virtual void update();
    virtual void setStyle(uint32_t style);
    virtual void setText(const char* text) { this->text = text; }
    virtual void setValue(int value) { this->value = value; }
    virtual void setColors(const uint32_t* colors) { this->colors = colors; }
    virtual void setData(void* data) { rows = (PageListRows*)data; }

  private:
    PageListRows* rows = nullptr;
};

} // namespace stc

#endif /* CONTROLLER_MODULES_PAGE_PAGELISTCONTROL_H_ */
