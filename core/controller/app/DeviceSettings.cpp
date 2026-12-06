#include "DeviceSettings.h"

#include "ConfigManager.h"
#include "display.h"

#include <string.h>

namespace stc
{

DeviceSettings deviceSettings;

const char* const DeviceSettings::levelNames[kLevelCount] = { "Low", "Medium", "High" };

// stock values (mtStructs.h PADS_LIGHT_*_DEFAULT, connfigMenuActions.cpp setDisplayBrightness)
static constexpr uint8_t kPadsLightBackDefault = 10;
static constexpr uint8_t kPadsLightFrontDefault = 31;
static const uint8_t kDisplayBacklight[DeviceSettings::kLevelCount] = { 20, 50, 128 };

void DeviceSettings::init(ConfigManager* store)
{
    this->store = store;
    setDefaults();
}

void DeviceSettings::setDefaults()
{
    memset(&data, 0, sizeof(data));
    data.magic = kMagic;
    data.version = kVersion;
    data.size = sizeof(Block);
    data.displayBrightness = kHigh; // stock defaults (mtConfig.cpp)
    data.padsBrightness = kHigh;
}

uint8_t DeviceSettings::checksum(const Block& block)
{
    const uint8_t* p = (const uint8_t*)&block;
    uint8_t sum = 0x5A;
    for (size_t i = 0; i < sizeof(Block) - 1; i++)
    {
        sum = (uint8_t)((sum << 1) | (sum >> 7)) ^ p[i];
    }
    return sum;
}

bool DeviceSettings::load()
{
    setDefaults();
    if (store == nullptr)
    {
        return false;
    }

    Block block;
    if (!store->readData(0, &block, sizeof(block)))
    {
        return false;
    }

    if (block.magic != kMagic || block.version != kVersion || block.size != sizeof(Block) ||
        block.checksum != checksum(block))
    {
        return false;
    }

    data = block;
    if (data.displayBrightness >= kLevelCount)
    {
        data.displayBrightness = kHigh;
    }
    if (data.padsBrightness >= kLevelCount)
    {
        data.padsBrightness = kHigh;
    }
    return true;
}

void DeviceSettings::save()
{
    if (store == nullptr)
    {
        return;
    }
    data.checksum = checksum(data);
    store->writeData(0, &data, sizeof(data));
    dirty = false;
}

void DeviceSettings::saveIfDirty()
{
    if (dirty)
    {
        save();
    }
}

void DeviceSettings::update()
{
    if (dirty && dirtyTimer > 2000)
    {
        save();
    }
}

void DeviceSettings::markDirty()
{
    dirty = true;
    dirtyTimer = 0;
}

void DeviceSettings::apply()
{
    display.setBacklightBrightness(kDisplayBacklight[data.displayBrightness]);
}

void DeviceSettings::setDisplayBrightness(uint8_t level)
{
    if (level >= kLevelCount || level == data.displayBrightness)
    {
        return;
    }
    data.displayBrightness = level;
    apply();
    markDirty();
}

void DeviceSettings::setPadsBrightness(uint8_t level)
{
    if (level >= kLevelCount || level == data.padsBrightness)
    {
        return;
    }
    data.padsBrightness = level;
    markDirty();
}

uint8_t DeviceSettings::padsLightFront() const
{
    return (kPadsLightFrontDefault * (data.padsBrightness + 1)) / 3;
}

uint8_t DeviceSettings::padsLightBack() const
{
    return (kPadsLightBackDefault * (data.padsBrightness + 1)) / 3;
}

uint8_t DeviceSettings::padsLightBackDim() const
{
    return ((kPadsLightBackDefault / 2) * (data.padsBrightness + 1)) / 3;
}

} // namespace stc
