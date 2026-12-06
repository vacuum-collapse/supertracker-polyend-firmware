#ifndef SOURCE_CONTROLLERSTOREIMPL_H_
#define SOURCE_CONTROLLERSTOREIMPL_H_

#ifdef CONTROLLER_FW

#include "ConfigManager.h"

// Controller settings in the Teensy EEPROM, address 0 = EEPROM byte 512. Bytes 0..511 belong to the stock
// firmware (byte 0 = start state, 10..258 = stock config) and are never written through this store.
class ControllerStoreImpl final : public ConfigManager
{
  public:
    static constexpr int kEepromBase = 512;
    static constexpr int kSize = 4096 - kEepromBase;

    virtual bool readData(int address, void* data, int size) override;
    virtual void writeData(int address, void* data, int size) override;
};

#endif // CONTROLLER_FW

#endif /* SOURCE_CONTROLLERSTOREIMPL_H_ */
