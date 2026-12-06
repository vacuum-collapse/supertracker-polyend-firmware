#ifdef CONTROLLER_FW

#include "ControllerStoreImpl.h"
#include "FileSystemImpl.h"

void ControllerStoreImpl::init(FileSystem* fileSystem)
{
    this->fileSystem = fileSystem;
}

bool ControllerStoreImpl::readData(int address, void* data, int size)
{
    if (fileSystem == nullptr || address < 0 || size < 0 || address + size > kSize)
    {
        return false;
    }
    if (!fileSystem->isSdCardInserted() || !fileSystem->exists(kFilePath))
    {
        return false;
    }

    auto openFileInfo = fileSystem->openFile(kFilePath);
    auto isOpen = std::get<0>(openFileInfo);
    auto file = std::get<1>(openFileInfo);
    if (!isOpen)
    {
        return false;
    }

    bool ok = fileSystem->seekFile(address, file) &&
              fileSystem->readFile(data, size, file) == (size_t)size;
    fileSystem->closeFile(file);
    return ok;
}

void ControllerStoreImpl::writeData(int address, void* data, int size)
{
    if (fileSystem == nullptr || address < 0 || size <= 0 || address + size > kSize)
    {
        return;
    }
    if (!fileSystem->isSdCardInserted())
    {
        return;
    }

    auto openFileInfo = fileSystem->openFile(kFilePath, FileSystem::FileOpenMode::kWriteOpen);
    auto isOpen = std::get<0>(openFileInfo);
    auto file = std::get<1>(openFileInfo);
    if (isOpen)
    {
        fileSystem->seekFile(address, file);
        fileSystem->writeFile(data, size, file);
        fileSystem->closeFile(file);
    }
}

#endif // CONTROLLER_FW
