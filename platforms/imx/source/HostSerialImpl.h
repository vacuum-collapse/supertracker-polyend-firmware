#ifndef SOURCE_HOSTSERIALIMPL_H_
#define SOURCE_HOSTSERIALIMPL_H_

#ifdef CONTROLLER_FW

#include "Platform.h"

// HostSerial on the USB CDC serial function of the composite device (usb/controller_com.c).
// Non-blocking: write() only takes what the send queue has room for and returns that count.
class HostSerialImpl final : public HostSerial
{
  public:
    virtual int available() override;
    virtual int read(uint8_t* buf, int max) override;
    virtual int writeAvailable() override;
    virtual int write(const uint8_t* buf, int len) override;
    virtual void flush() override;
    virtual bool configured() override;
    virtual bool connected() override;
    virtual uint32_t serialNumber() override;
};

#endif // CONTROLLER_FW

#endif /* SOURCE_HOSTSERIALIMPL_H_ */
