#ifndef SOURCE_CONTROLLERSTOREIMPL_H_
#define SOURCE_CONTROLLERSTOREIMPL_H_

#ifdef CONTROLLER_FW

#include "ConfigManager.h"

class FileSystem;

// Controller settings in a file of their own on the SD card (this platform has no EEPROM; Tracker CE keeps its
// configuration in /trackerConfig the same way, see ConfigManagerImpl). The stock configuration file is never
// touched. Without a card the settings are the defaults and are not saved.
class ControllerStoreImpl final : public ConfigManager
{
  public:
    static constexpr char kFilePath[] = "/stcControllerConfig";
    static constexpr int kSize = 4096;

    virtual bool readData(int address, void* data, int size) override;
    virtual void writeData(int address, void* data, int size) override;

    void init(FileSystem* fileSystem);

  private:
    FileSystem* fileSystem = nullptr;
};

#endif // CONTROLLER_FW

#endif /* SOURCE_CONTROLLERSTOREIMPL_H_ */
