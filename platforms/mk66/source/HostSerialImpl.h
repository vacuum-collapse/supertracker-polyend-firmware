#ifndef SOURCE_HOSTSERIALIMPL_H_
#define SOURCE_HOSTSERIALIMPL_H_

#ifdef CONTROLLER_FW

#include "Platform.h"

// HostSerial on the Teensy USB CDC serial port (`Serial`, interfaces 0/1 of the composite descriptor).
// Non-blocking: write() only fills packet buffers that are free right now and returns what it took.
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

  private:
    bool pending = false;
};

#endif // CONTROLLER_FW

#endif /* SOURCE_HOSTSERIALIMPL_H_ */
