/*
 * SuperTracker controller firmware: the USB CDC serial port as a byte port to the host computer.
 * Used instead of virtual_com.c (the debug console's port) when the firmware is built with CONTROLLER_FW.
 */
#ifndef _USB_CONTROLLER_COM_H_
#define _USB_CONTROLLER_COM_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /* All of these are called from the main loop, as are the USB class callbacks (USB_DEVICE_CONFIG_USE_TASK). */
    int ControllerCom_Available(void);                         /* bytes received and not read yet */
    int ControllerCom_Read(uint8_t* buffer, int max);          /* returns the count read */
    int ControllerCom_WriteAvailable(void);                    /* bytes ControllerCom_Write can take now */
    int ControllerCom_Write(const uint8_t* buffer, int length); /* returns the count taken */
    void ControllerCom_Flush(void);                            /* starts sending what is queued */
    int ControllerCom_Configured(void);                        /* the host selected the configuration */
    int ControllerCom_Connected(void);                         /* configured and the host holds DTR */

#ifdef __cplusplus
}
#endif

#endif /* _USB_CONTROLLER_COM_H_ */
