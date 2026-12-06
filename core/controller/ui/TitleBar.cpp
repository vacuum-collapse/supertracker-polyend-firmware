#include "TitleBar.h"

#include "display.h"

#include <string.h>

namespace stc
{

void TitleBar::copyText(char* dest, const char* src, uint8_t maxChars)
{
    if (src == nullptr)
    {
        dest[0] = 0;
        return;
    }
    strncpy(dest, src, kTextSize - 1);
    dest[kTextSize - 1] = 0;
    // The title and the right label share the bar with the song timer in the middle (x 280..470): a longer text
    // (a 40-character project name, a keyboard title) is cut with ".." instead of being drawn over the timer.
    if (maxChars >= 3 && maxChars < kTextSize && strlen(dest) > maxChars)
    {
        dest[maxChars - 2] = '.';
        dest[maxChars - 1] = '.';
        dest[maxChars] = 0;
    }
}

void TitleBar::initControls()
{
    strControlProperties prop;
    prop.x = 9;
    prop.y = 13;
    prop.w = 270;
    prop.colors = display.getTheme().topBarLabelColors;
    prop.style = (controlStyleCenterY | controlStyleFont4 | controlStyleLimitTextWidth);
    prop.text = titleText;
    titleLabel = display.createControl<cLabel>(&prop);

    strControlProperties centre;
    centre.x = 280;
    centre.y = 0;
    centre.h = 26;
    centre.colors = display.getTheme().songTimerLabelColors;
    centre.style = (controlStyleCenterY | controlStyleFont4);
    centre.text = centreText;
    centreLabel = display.createControl<cLabel>(&centre);

    prop.x = 790;
    prop.y = 13;
    prop.w = 0;
    prop.colors = display.getTheme().topBarLabelColors;
    prop.style = (controlStyleRightX | controlStyleCenterY | controlStyleFont4);
    prop.text = rightText;
    rightLabel = display.createControl<cLabel>(&prop);

    barLabelData.line.color = display.getTheme().topBarLabelColors[2];
    barLabelData.line.x1 = 0;
    barLabelData.line.x2 = 800;
    barLabelData.line.y1 = 28;
    barLabelData.line.y2 = 28;

    strControlProperties barProp;
    barProp.style = (controlStyleBackground | controlStyleSpecialFx);
    barProp.colors = display.getTheme().topBarLabelColors;
    barProp.x = 0;
    barProp.y = 0;
    barProp.w = 800;
    barProp.h = 28;
    barProp.value = 0;
    barProp.data = &barLabelData;
    bar = display.createControl<cLabel>(&barProp);
}

void TitleBar::refreshColors()
{
    display.setControlColors(titleLabel, display.getTheme().topBarLabelColors);
    display.setControlColors(centreLabel, display.getTheme().songTimerLabelColors);
    display.setControlColors(rightLabel, display.getTheme().topBarLabelColors);
    barLabelData.line.color = display.getTheme().topBarLabelColors[2];
    display.setControlColors(bar, display.getTheme().topBarLabelColors);
}

void TitleBar::show(bool showRight)
{
    display.setControlShow(bar);
    display.refreshControl(bar);

    display.setControlShow(titleLabel);
    display.refreshControl(titleLabel);

    display.setControlShow(centreLabel);
    display.refreshControl(centreLabel);

    if (showRight)
    {
        display.setControlShow(rightLabel);
    }
    else
    {
        display.setControlHide(rightLabel);
    }
    display.refreshControl(rightLabel);

    visible = true;
}

void TitleBar::hide()
{
    display.setControlHide(titleLabel);
    display.setControlHide(centreLabel);
    display.setControlHide(rightLabel);
    display.setControlHide(bar);
    display.refreshControl(bar);

    visible = false;
}

void TitleBar::setTitle(const char* text)
{
    copyText(titleText, text, kTitleChars);
    if (overrideActive)
    {
        return;
    }
    display.setControlText(titleLabel, titleText);
    display.refreshControl(titleLabel);
}

void TitleBar::setCentreText(const char* text)
{
    copyText(centreText, text);
    display.setControlText(centreLabel, centreText);
    display.refreshControl(centreLabel);
}

void TitleBar::setRightLabel(const char* text)
{
    copyText(rightText, text, kRightChars);
    if (overrideActive)
    {
        return;
    }
    display.setControlText(rightLabel, rightText);
    display.refreshControl(rightLabel);
}

void TitleBar::setOverride(const char* title, const char* right)
{
    overrideActive = true;
    copyText(overrideTitle, title, kTitleChars);
    copyText(overrideRight, right, kRightChars);
    display.setControlText(titleLabel, overrideTitle);
    display.refreshControl(titleLabel);
    display.setControlText(rightLabel, overrideRight);
    display.refreshControl(rightLabel);
}

void TitleBar::clearOverride()
{
    if (!overrideActive)
    {
        return;
    }
    overrideActive = false;
    display.setControlText(titleLabel, titleText);
    display.refreshControl(titleLabel);
    display.setControlText(rightLabel, rightText);
    display.refreshControl(rightLabel);
}

void TitleBar::showCentreText(bool show)
{
    if (show)
    {
        display.setControlShow(centreLabel);
    }
    else
    {
        display.setControlHide(centreLabel);
    }
    display.refreshControl(centreLabel);
}

void TitleBar::showRightLabel(bool show)
{
    if (show)
    {
        display.setControlShow(rightLabel);
    }
    else
    {
        display.setControlHide(rightLabel);
    }
    display.refreshControl(rightLabel);
}

} // namespace stc
