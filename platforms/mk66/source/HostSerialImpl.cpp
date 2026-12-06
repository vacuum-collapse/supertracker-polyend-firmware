#ifdef CONTROLLER_FW

#include "HostSerialImpl.h"
#include "usb_dev.h"
#include "usb_serial.h"
#include "usb_names.h"

// usb_serial.c queues at most this many packets for the CDC IN endpoint (TX_PACKET_LIMIT there)
static constexpr int kTxPacketLimit = 8;

int HostSerialImpl::available()
{
    if (!usb_configuration)
    {
        return 0;
    }
    return usb_serial_available();
}

int HostSerialImpl::read(uint8_t* buf, int max)
{
    if (max <= 0 || !usb_configuration)
    {
        return 0;
    }
    return usb_serial_read(buf, max); // returns what is buffered, never waits
}

int HostSerialImpl::writeAvailable()
{
    if (!usb_configuration)
    {
        return 0;
    }

    int queued = usb_tx_packet_count(CDC_TX_ENDPOINT);
    int freePackets = kTxPacketLimit - queued - 1;
    if (freePackets < 0)
    {
        freePackets = 0;
    }

    return usb_serial_write_buffer_free() + freePackets * CDC_TX_SIZE;
}

int HostSerialImpl::write(const uint8_t* buf, int len)
{
    int written = 0;

    while (written < len)
    {
        // free space in the packet being filled; 0 when the queue is full or no buffer is free
        int space = usb_serial_write_buffer_free();
        if (space <= 0)
        {
            break;
        }

        int chunk = len - written;
        if (chunk > space)
        {
            chunk = space;
        }

        // a chunk that fits the current packet never waits in usb_serial_write
        if (usb_serial_write(buf + written, chunk) < 0)
        {
            break;
        }
        written += chunk;
        pending = true;
    }

    return written;
}

void HostSerialImpl::flush()
{
    if (pending && usb_configuration)
    {
        usb_serial_flush_output();
    }
    pending = false;
}

bool HostSerialImpl::configured()
{
    return usb_configuration != 0;
}

bool HostSerialImpl::connected()
{
    return (bool)Serial;
}

// The decimal string usb_init_serialnumber() put into the serial number descriptor (the chip's MAC-based
// number, times 10 when it is short), parsed back: the same number the host sees as iSerialNumber.
uint32_t HostSerialImpl::serialNumber()
{
    uint32_t n = 0;
    int len = (usb_string_serial_number.bLength - 2) / 2;
    for (int i = 0; i < len && i < 10; i++)
    {
        uint16_t c = usb_string_serial_number.wString[i];
        if (c < '0' || c > '9')
        {
            break;
        }
        n = n * 10 + (c - '0');
    }
    return n;
}

#endif // CONTROLLER_FW
