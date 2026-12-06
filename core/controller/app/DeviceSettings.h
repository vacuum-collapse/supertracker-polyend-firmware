#ifndef CONTROLLER_APP_DEVICESETTINGS_H_
#define CONTROLLER_APP_DEVICESETTINGS_H_

#include "elapsedMillis.h"

#include <stdint.h>

class ConfigManager;

namespace stc
{

// Settings of the controller itself, kept in the EEPROM from byte 512 on (Platform::getControllerStore()) with
// their own magic. The stock bytes 0..511 are never written (byte 0, the start state, is the platform's).
class DeviceSettings
{
  public:
    enum Level : uint8_t
    {
        kLow,
        kMedium,
        kHigh,
        kLevelCount
    };

    static const char* const levelNames[kLevelCount]; // "Low", "Medium", "High" as the stock Config menu

    void init(ConfigManager* store);
    bool load(); // false: no valid block, the defaults are used
    void save();
    void saveIfDirty();
    void update(); // writes a changed block 2 s after the last change

    void apply(); // display backlight from the current values

    uint8_t getDisplayBrightness() const { return data.displayBrightness; }
    uint8_t getPadsBrightness() const { return data.padsBrightness; }
    void setDisplayBrightness(uint8_t level);
    void setPadsBrightness(uint8_t level);

    // pad LED levels as the stock Config "Pads brightness" (connfigMenuActions.cpp setPadsBrightness)
    uint8_t padsLightFront() const;
    uint8_t padsLightBack() const;
    uint8_t padsLightBackDim() const;

  private:
    static constexpr uint32_t kMagic = 0x31435453; // "STC1"
    static constexpr uint8_t kVersion = 1;

    struct Block
    {
        uint32_t magic;
        uint8_t version;
        uint8_t size;
        uint8_t displayBrightness;
        uint8_t padsBrightness;
        uint8_t reserved[7];
        uint8_t checksum;
    };
    static_assert(sizeof(Block) == 16, "DeviceSettings block layout");

    static uint8_t checksum(const Block& block);
    void setDefaults();
    void markDirty();

    ConfigManager* store = nullptr;
    Block data;
    bool dirty = false;
    elapsedMillis dirtyTimer;
};

extern DeviceSettings deviceSettings;

} // namespace stc

#endif /* CONTROLLER_APP_DEVICESETTINGS_H_ */
