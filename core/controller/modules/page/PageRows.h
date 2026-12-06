#ifndef CONTROLLER_MODULES_PAGE_PAGEROWS_H_
#define CONTROLLER_MODULES_PAGE_PAGEROWS_H_

#include "barControl.h"
#include "commonControls.h"

#include <stdint.h>

namespace stc
{

// Several stock labels / level bars drawn by ONE display control, so that a row of eight costs one of the 65
// control slots (core/controller/README.md, "Control budget"). Each entry is drawn exactly as a stock cLabel /
// cBar with that position, style, colours and text / value would draw it (the stock update() runs once per
// entry). The module owns the data (setControlData / the data of the properties) and refreshes the one control
// after changing entries; the control is shown while any entry is (see shownCount()).

struct PageLabelRowData
{
    static constexpr uint8_t kMax = 8;
    struct Entry
    {
        bool shown;
        int16_t x, y, w, h;
        uint32_t style;          // cLabel styles (no controlStyleShow needed)
        const uint32_t* colors;  // cLabel colour table
        const char* text;        // kept as a pointer, as cLabel does
    };
    Entry entry[kMax];

    void clear();
    uint8_t shownCount() const;
};

class PageLabelRow : public cLabel
{
  public:
    PageLabelRow(strControlProperties* properties = nullptr);
    virtual void update() override;
    virtual void setData(void* data) override { rowData = (PageLabelRowData*)data; }

  private:
    PageLabelRowData* rowData = nullptr;
};

struct PageMeterRowData
{
    static constexpr uint8_t kMax = 8;
    struct Entry
    {
        bool shown;
        int16_t x, y, w, h;
        uint32_t style;          // cBar styles
        int value;               // 0..100
        const uint32_t* colors;  // cBar colour table
        strBarData bar;          // changingColor / colour of the fill
    };
    Entry entry[kMax];

    void clear();
    uint8_t shownCount() const;
};

class PageMeterRow : public cBar
{
  public:
    PageMeterRow(strControlProperties* properties = nullptr);
    virtual void update() override;
    virtual void setData(void* data) override { rowData = (PageMeterRowData*)data; }

  private:
    PageMeterRowData* rowData = nullptr;
};

} // namespace stc

#endif /* CONTROLLER_MODULES_PAGE_PAGEROWS_H_ */
