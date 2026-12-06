#ifndef CONTROLLER_UI_TITLEBAR_H_
#define CONTROLLER_UI_TITLEBAR_H_

#include "commonControls.h"
#include "displayStructs.h"

namespace stc
{

// The bar at the top of the screen (y 0..28) at the stock geometry (core/interface/core/titleBar.cpp):
// left title (x 9, max 270 px), centre text (x 280, where the stock song timer sits), right label
// (right-aligned at x 790). Created once at boot, shared by all modules. Texts are copied.
// The centre belongs to the song timer (ui/overlays/SongTimer): the Interface rewrites it every pass.
class TitleBar
{
  public:
    static constexpr int kTextSize = 48;

    void initControls();
    void refreshColors();

    void show(bool showRightLabel = true);
    void hide();
    bool isVisible() const { return visible; }

    void setTitle(const char* text);
    void setCentreText(const char* text);
    void setRightLabel(const char* text);
    void showCentreText(bool show);
    void showRightLabel(bool show);

    const char* getTitle() const { return titleText; }
    const char* getCentreText() const { return centreText; }
    const char* getRightLabel() const { return rightText; }

    // An overlay (the text keyboard) shows its own title: while an override is set, setTitle() and
    // setRightLabel() only store the module's texts; clearOverride() shows them again.
    void setOverride(const char* title, const char* right);
    void clearOverride();
    bool hasOverride() const { return overrideActive; }

  private:
    static void copyText(char* dest, const char* src, uint8_t maxChars = 0);
    // characters that fit left of the song timer (270 px) and right of it (790 - 475 px) in the bar's font
    static constexpr uint8_t kTitleChars = 26;
    static constexpr uint8_t kRightChars = 30;

    bool visible = false;

    hControl titleLabel = -1;
    hControl centreLabel = -1;
    hControl rightLabel = -1;
    hControl bar = -1;

    strLabelData barLabelData;

    char titleText[kTextSize] = { 0 };
    char centreText[kTextSize] = { 0 };
    char rightText[kTextSize] = { 0 };

    bool overrideActive = false;
    char overrideTitle[kTextSize] = { 0 };
    char overrideRight[kTextSize] = { 0 };
};

} // namespace stc

#endif /* CONTROLLER_UI_TITLEBAR_H_ */
