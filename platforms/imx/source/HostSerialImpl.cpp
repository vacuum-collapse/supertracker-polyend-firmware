#ifdef CONTROLLER_FW

#include "HostSerialImpl.h"
#include "controller_com.h"

int HostSerialImpl::available()
{
    return ControllerCom_Available();
}

int HostSerialImpl::read(uint8_t* buf, int max)
{
    return ControllerCom_Read(buf, max);
}

int HostSerialImpl::writeAvailable()
{
    return ControllerCom_WriteAvailable();
}

int HostSerialImpl::write(const uint8_t* buf, int len)
{
    return ControllerCom_Write(buf, len);
}

void HostSerialImpl::flush()
{
    ControllerCom_Flush();
}

bool HostSerialImpl::configured()
{
    return ControllerCom_Configured() != 0;
}

bool HostSerialImpl::connected()
{
    return ControllerCom_Connected() != 0;
}

// The device descriptor of this platform has no serial number string (iSerialNumber is 0, as in Tracker CE):
// there is no number to report.
uint32_t HostSerialImpl::serialNumber()
{
    return 0;
}

#endif // CONTROLLER_FW
