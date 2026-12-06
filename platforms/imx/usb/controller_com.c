/*
 * Copyright (c) 2015, Freescale Semiconductor, Inc.
 * Copyright 2016 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * SuperTracker controller firmware (CONTROLLER_FW): the CDC ACM function of the composite device as a byte
 * port to the host computer. This file takes the place of virtual_com.c, from which the class request
 * handling below is taken; the data path is new: received packets go into a ring buffer the application
 * reads, and the application's bytes are queued and sent in the background. Nothing here waits.
 *
 * The class callbacks run from USB_DeviceTaskFunction (USB_DEVICE_CONFIG_USE_TASK is 1), which the main loop
 * calls through USB_Task, so they never interrupt the ControllerCom_* calls.
 */
#ifdef CONTROLLER_FW

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "clock_config.h"
#include "fsl_device_registers.h"

#include "usb_device_config.h"

#include "usb.h"
#include "usb_device.h"

#include "usb_device_class.h"

#include "usb_device_cdc_acm.h"
#include "usb_device_ch9.h"

#include "usb_device_descriptor.h"

#include "composite.h"
#include "controller_com.h"

/*******************************************************************************
 * Definitions
 ******************************************************************************/
/* Received bytes the application has not read yet. Reception pauses (the endpoint answers NAK) while less
 * than one packet is free. */
#define CONTROLLER_COM_RX_SIZE (4096U)
/* Bytes the application queued while a transfer is under way. */
#define CONTROLLER_COM_TX_SIZE (8192U)
/* Largest single IN transfer. */
#define CONTROLLER_COM_TX_CHUNK (2048U)

/*******************************************************************************
 * Variables
 ******************************************************************************/
extern usb_device_endpoint_struct_t g_cdcVcomDicEndpoints[];

/* Line coding of cdc device */
USB_DMA_INIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE)
static uint8_t s_lineCoding[LINE_CODING_SIZE] = {
    /* E.g. 0x00,0xC2,0x01,0x00 : 0x0001C200 is 115200 bits per second */
    (LINE_CODING_DTERATE >> 0U) & 0x000000FFU,
    (LINE_CODING_DTERATE >> 8U) & 0x000000FFU,
    (LINE_CODING_DTERATE >> 16U) & 0x000000FFU,
    (LINE_CODING_DTERATE >> 24U) & 0x000000FFU,
    LINE_CODING_CHARFORMAT,
    LINE_CODING_PARITYTYPE,
    LINE_CODING_DATABITS
};

/* Abstract state of cdc device */
USB_DMA_INIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE)
static uint8_t s_abstractState[COMM_FEATURE_DATA_SIZE] = { (STATUS_ABSTRACT_STATE >> 0U) & 0x00FFU,
                                                           (STATUS_ABSTRACT_STATE >> 8U) &
                                                             0x00FFU };

/* Country code of cdc device */
USB_DMA_INIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE)
static uint8_t s_countryCode[COMM_FEATURE_DATA_SIZE] = { (COUNTRY_SETTING >> 0U) & 0x00FFU,
                                                         (COUNTRY_SETTING >> 8U) & 0x00FFU };

/* CDC ACM information */
USB_DMA_NONINIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE) static usb_cdc_acm_info_t s_usbCdcAcmInfo;
/* The packet being received and the transfer being sent */
USB_DMA_NONINIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE) static uint8_t s_recvPacket[DATA_BUFF_SIZE];
USB_DMA_NONINIT_DATA_ALIGN(USB_DATA_ALIGN_SIZE) static uint8_t s_sendChunk[CONTROLLER_COM_TX_CHUNK];

static usb_device_composite_struct_t* g_deviceComposite;

/* ring buffers: head = next byte to write, tail = next byte to read, one slot kept free */
static uint8_t s_rxRing[CONTROLLER_COM_RX_SIZE];
static uint32_t s_rxHead;
static uint32_t s_rxTail;
static uint8_t s_txRing[CONTROLLER_COM_TX_SIZE];
static uint32_t s_txHead;
static uint32_t s_txTail;

static uint8_t s_recvArmed;   /* a receive transfer is scheduled on the OUT endpoint */
static uint8_t s_sendBusy;    /* a transfer is under way on the IN endpoint */
static uint8_t s_sendZlp;     /* the transfer under way ended on a full packet: a zero-length one follows */

/*******************************************************************************
 * Code
 ******************************************************************************/
static uint32_t rxUsed(void)
{
    return (s_rxHead + CONTROLLER_COM_RX_SIZE - s_rxTail) % CONTROLLER_COM_RX_SIZE;
}

static uint32_t rxFree(void)
{
    return CONTROLLER_COM_RX_SIZE - 1U - rxUsed();
}

static uint32_t txUsed(void)
{
    return (s_txHead + CONTROLLER_COM_TX_SIZE - s_txTail) % CONTROLLER_COM_TX_SIZE;
}

static uint32_t txFree(void)
{
    return CONTROLLER_COM_TX_SIZE - 1U - txUsed();
}

static void resetData(void)
{
    s_rxHead = 0U;
    s_rxTail = 0U;
    s_txHead = 0U;
    s_txTail = 0U;
    s_recvArmed = 0U;
    s_sendBusy = 0U;
    s_sendZlp = 0U;
}

/* Schedules the next receive transfer when the ring has room for a whole packet. */
static void armReceive(void)
{
    if ((NULL == g_deviceComposite) || (1U != g_deviceComposite->cdcVcom.attach) || (0U != s_recvArmed))
    {
        return;
    }
    if (rxFree() < g_cdcVcomDicEndpoints[1].maxPacketSize)
    {
        return;
    }
    if (kStatus_USB_Success == USB_DeviceCdcAcmRecv(g_deviceComposite->cdcVcom.cdcAcmHandle,
                                                    USB_CDC_VCOM_DIC_BULK_OUT_ENDPOINT,
                                                    s_recvPacket,
                                                    g_cdcVcomDicEndpoints[1].maxPacketSize))
    {
        s_recvArmed = 1U;
    }
}

/* Starts the next IN transfer from the queue when none is under way. */
static void startSend(void)
{
    uint32_t count;
    uint32_t i;

    if ((NULL == g_deviceComposite) || (1U != g_deviceComposite->cdcVcom.attach) || (0U != s_sendBusy))
    {
        return;
    }

    count = txUsed();
    if (0U == count)
    {
        return;
    }
    if (count > CONTROLLER_COM_TX_CHUNK)
    {
        count = CONTROLLER_COM_TX_CHUNK;
    }
    for (i = 0U; i < count; i++)
    {
        s_sendChunk[i] = s_txRing[(s_txTail + i) % CONTROLLER_COM_TX_SIZE];
    }

    if (kStatus_USB_Success == USB_DeviceCdcAcmSend(g_deviceComposite->cdcVcom.cdcAcmHandle,
                                                    USB_CDC_VCOM_DIC_BULK_IN_ENDPOINT,
                                                    s_sendChunk,
                                                    count))
    {
        s_txTail = (s_txTail + count) % CONTROLLER_COM_TX_SIZE;
        s_sendBusy = 1U;
        /* a transfer that ends on a full packet needs a zero-length packet, or the host waits for more */
        s_sendZlp = (0U == (count % g_cdcVcomDicEndpoints[0].maxPacketSize)) ? 1U : 0U;
    }
}

/*!
 * @brief CDC class specific callback function.
 *
 * This function handles the CDC class specific requests.
 *
 * @param handle          The CDC ACM class handle.
 * @param event           The CDC ACM class event type.
 * @param param           The parameter of the class specific request.
 *
 * @return A USB error code or kStatus_USB_Success.
 */
usb_status_t USB_DeviceCdcVcomCallback(class_handle_t handle, uint32_t event, void* param)
{
    usb_status_t error = kStatus_USB_InvalidRequest;
    uint32_t len;
    uint32_t i;
    uint8_t* uartBitmap;
    usb_cdc_acm_info_t* acmInfo = &s_usbCdcAcmInfo;
    usb_device_cdc_acm_request_param_struct_t* acmReqParam;
    usb_device_endpoint_callback_message_struct_t* epCbParam;
    acmReqParam = (usb_device_cdc_acm_request_param_struct_t*)param;
    epCbParam = (usb_device_endpoint_callback_message_struct_t*)param;
    switch (event)
    {
        case kUSB_DeviceCdcEventSendResponse:
        {
            error = kStatus_USB_Success;
            if (USB_CANCELLED_TRANSFER_LENGTH == epCbParam->length)
            {
                /* cancelled (bus reset, new configuration): what was under way is lost */
                s_sendBusy = 0U;
                s_sendZlp = 0U;
                break;
            }
            if (0U != s_sendZlp)
            {
                s_sendZlp = 0U;
                if (kStatus_USB_Success ==
                    USB_DeviceCdcAcmSend(handle, USB_CDC_VCOM_DIC_BULK_IN_ENDPOINT, NULL, 0))
                {
                    break; /* still busy: the zero-length packet's completion comes here again */
                }
            }
            s_sendBusy = 0U;
            startSend();
        }
        break;
        case kUSB_DeviceCdcEventRecvResponse:
        {
            error = kStatus_USB_Success;
            s_recvArmed = 0U;
            if (1U == g_deviceComposite->cdcVcom.attach)
            {
                len = epCbParam->length;
                if ((USB_CANCELLED_TRANSFER_LENGTH != len) && (len <= rxFree()))
                {
                    for (i = 0U; i < len; i++)
                    {
                        s_rxRing[s_rxHead] = epCbParam->buffer[i];
                        s_rxHead = (s_rxHead + 1U) % CONTROLLER_COM_RX_SIZE;
                    }
                }
                armReceive();
            }
        }
        break;
        case kUSB_DeviceCdcEventSerialStateNotif:
            ((usb_device_cdc_acm_struct_t*)handle)->hasSentState = 0;
            error = kStatus_USB_Success;
            break;
        case kUSB_DeviceCdcEventSendEncapsulatedCommand:
            break;
        case kUSB_DeviceCdcEventGetEncapsulatedResponse:
            break;
        case kUSB_DeviceCdcEventSetCommFeature:
            if (USB_DEVICE_CDC_FEATURE_ABSTRACT_STATE == acmReqParam->setupValue)
            {
                if (1 == acmReqParam->isSetup)
                {
                    *(acmReqParam->buffer) = s_abstractState;
                    *(acmReqParam->length) = sizeof(s_abstractState);
                }
                else
                {
                    /* no action, data phase, s_abstractState has been assigned */
                }
                error = kStatus_USB_Success;
            }
            else if (USB_DEVICE_CDC_FEATURE_COUNTRY_SETTING == acmReqParam->setupValue)
            {
                if (1 == acmReqParam->isSetup)
                {
                    *(acmReqParam->buffer) = s_countryCode;
                    *(acmReqParam->length) = sizeof(s_countryCode);
                }
                else
                {
                    /* no action, data phase, s_countryCode has been assigned */
                }
                error = kStatus_USB_Success;
            }
            else
            {
                /* no action, return kStatus_USB_InvalidRequest */
            }
            break;
        case kUSB_DeviceCdcEventGetCommFeature:
            if (USB_DEVICE_CDC_FEATURE_ABSTRACT_STATE == acmReqParam->setupValue)
            {
                *(acmReqParam->buffer) = s_abstractState;
                *(acmReqParam->length) = COMM_FEATURE_DATA_SIZE;
                error = kStatus_USB_Success;
            }
            else if (USB_DEVICE_CDC_FEATURE_COUNTRY_SETTING == acmReqParam->setupValue)
            {
                *(acmReqParam->buffer) = s_countryCode;
                *(acmReqParam->length) = COMM_FEATURE_DATA_SIZE;
                error = kStatus_USB_Success;
            }
            else
            {
                /* no action, return kStatus_USB_InvalidRequest */
            }
            break;
        case kUSB_DeviceCdcEventClearCommFeature:
            break;
        case kUSB_DeviceCdcEventGetLineCoding:
            *(acmReqParam->buffer) = s_lineCoding;
            *(acmReqParam->length) = LINE_CODING_SIZE;
            error = kStatus_USB_Success;
            break;
        case kUSB_DeviceCdcEventSetLineCoding:
        {
            if (1 == acmReqParam->isSetup)
            {
                *(acmReqParam->buffer) = s_lineCoding;
                *(acmReqParam->length) = sizeof(s_lineCoding);
            }
            else
            {
                /* no action, data phase, s_lineCoding has been assigned */
            }
            error = kStatus_USB_Success;
        }
        break;
        case kUSB_DeviceCdcEventSetControlLineState:
        {
            error = kStatus_USB_Success;
            s_usbCdcAcmInfo.dteStatus = acmReqParam->setupValue;
            /* activate/deactivate Tx carrier */
            if (acmInfo->dteStatus & USB_DEVICE_CDC_CONTROL_SIG_BITMAP_CARRIER_ACTIVATION)
            {
                acmInfo->uartState |= USB_DEVICE_CDC_UART_STATE_TX_CARRIER;
            }
            else
            {
                acmInfo->uartState &= (uint16_t)~USB_DEVICE_CDC_UART_STATE_TX_CARRIER;
            }

            /* activate carrier and DTE. Com port of terminal tool running on PC is open now */
            if (acmInfo->dteStatus & USB_DEVICE_CDC_CONTROL_SIG_BITMAP_DTE_PRESENCE)
            {
                acmInfo->uartState |= USB_DEVICE_CDC_UART_STATE_RX_CARRIER;
            }
            /* Com port of terminal tool running on PC is closed now */
            else
            {
                acmInfo->uartState &= (uint16_t)~USB_DEVICE_CDC_UART_STATE_RX_CARRIER;
            }

            /* Indicates to DCE if DTE is present or not */
            acmInfo->dtePresent =
              (acmInfo->dteStatus & USB_DEVICE_CDC_CONTROL_SIG_BITMAP_DTE_PRESENCE) ? true : false;

            /* Initialize the serial state buffer */
            acmInfo->serialStateBuf[0] = NOTIF_REQUEST_TYPE;                /* bmRequestType */
            acmInfo->serialStateBuf[1] = USB_DEVICE_CDC_NOTIF_SERIAL_STATE; /* bNotification */
            acmInfo->serialStateBuf[2] = 0x00;                              /* wValue */
            acmInfo->serialStateBuf[3] = 0x00;
            acmInfo->serialStateBuf[4] = 0x00; /* wIndex */
            acmInfo->serialStateBuf[5] = 0x00;
            acmInfo->serialStateBuf[6] = UART_BITMAP_SIZE; /* wLength */
            acmInfo->serialStateBuf[7] = 0x00;
            /* Notify to host the line state */
            acmInfo->serialStateBuf[4] = acmReqParam->interfaceIndex;
            /* Lower byte of UART BITMAP */
            uartBitmap =
              (uint8_t*)&acmInfo->serialStateBuf[NOTIF_PACKET_SIZE + UART_BITMAP_SIZE - 2];
            uartBitmap[0] = acmInfo->uartState & 0xFFu;
            uartBitmap[1] = (acmInfo->uartState >> 8) & 0xFFu;
            len = (uint32_t)(NOTIF_PACKET_SIZE + UART_BITMAP_SIZE);
            if (0 == ((usb_device_cdc_acm_struct_t*)handle)->hasSentState)
            {
                if (kStatus_USB_Success ==
                    USB_DeviceCdcAcmSend(
                      handle, USB_CDC_VCOM_CIC_INTERRUPT_IN_ENDPOINT, acmInfo->serialStateBuf, len))
                {
                    ((usb_device_cdc_acm_struct_t*)handle)->hasSentState = 1;
                }
            }

            if (1 == g_deviceComposite->cdcVcom.attach)
            {
                /* DTE present: the host opened the port; DTE gone: it closed it */
                g_deviceComposite->cdcVcom.startTransactions = acmInfo->dtePresent ? 1 : 0;
            }
        }
        break;
        case kUSB_DeviceCdcEventSendBreak:
            break;
        default:
            break;
    }

    return error;
}

/*!
 * @brief Application task function, called from the main loop (USB_Task).
 */
void USB_DeviceCdcVcomTask(void)
{
    armReceive(); /* after the application read: room for a packet again */
    startSend();
}

/*!
 * @brief Virtual COM device set configuration function.
 *
 * This function sets configuration for CDC class.
 *
 * @param handle The CDC ACM class handle.
 * @param configure The CDC ACM class configure index.
 *
 * @return A USB error code or kStatus_USB_Success.
 */
usb_status_t USB_DeviceCdcVcomSetConfigure(class_handle_t handle, uint8_t configure)
{
    (void)handle;
    if (USB_COMPOSITE_CONFIGURE_INDEX == configure)
    {
        /* a new configuration: nothing of the old connection is kept */
        resetData();
        g_deviceComposite->cdcVcom.attach = 1;
        g_deviceComposite->cdcVcom.startTransactions = 0;
        armReceive();
    }
    return kStatus_USB_Success;
}

/*!
 * @brief Virtual COM device initialization function.
 *
 * This function initializes the device with the composite device class information.
 *
 * @param deviceComposite The pointer to the composite device structure.
 *
 * @return A USB error code or kStatus_USB_Success.
 */
usb_status_t USB_DeviceCdcVcomInit(usb_device_composite_struct_t* deviceComposite)
{
    g_deviceComposite = deviceComposite;
    resetData();
    return kStatus_USB_Success;
}

/* The serial manager's USB port (the debug console) has no port in this build: its text is dropped. */
status_t USB_DeviceVcomWrite(uint8_t controller, uint8_t* buffer, uint32_t length)
{
    serial_manager_callback_message_t msg;

    (void)controller;
    msg.buffer = buffer;
    msg.length = length;
    if ((NULL != g_deviceComposite) && (NULL != g_deviceComposite->cdcVcom.tx_callback))
    {
        g_deviceComposite->cdcVcom.tx_callback(
          g_deviceComposite->cdcVcom.tx_param, &msg, kStatus_SerialManager_Success);
    }
    return kStatus_Success;
}

status_t USB_DeviceVcomRead(uint8_t controller, uint8_t* buffer, uint32_t length)
{
    (void)controller;
    (void)buffer;
    (void)length;
    return kStatus_Success;
}

status_t USB_DeviceVcomInstallTxCallback(uint8_t controller,
                                         serial_manager_callback_t callback,
                                         void* callbackParam)
{
    (void)controller;
    g_deviceComposite->cdcVcom.tx_callback = callback;
    g_deviceComposite->cdcVcom.tx_param = callbackParam;

    return kStatus_Success;
}

status_t USB_DeviceVcomInstallRxCallback(uint8_t controller,
                                         serial_manager_callback_t callback,
                                         void* callbackParam)
{
    (void)controller;
    g_deviceComposite->cdcVcom.rx_callback = callback;
    g_deviceComposite->cdcVcom.rx_param = callbackParam;

    return kStatus_Success;
}

uint8_t USB_DeviceVcomClear()
{
    usb_cdc_acm_info_t* acmInfo = &s_usbCdcAcmInfo;
    return !(acmInfo->uartState & USB_DEVICE_CDC_UART_STATE_RX_CARRIER);
}

/*******************************************************************************
 * The byte port
 ******************************************************************************/
int ControllerCom_Configured(void)
{
    return (NULL != g_deviceComposite) && (0U != g_deviceComposite->attach) &&
           (1U == g_deviceComposite->cdcVcom.attach);
}

int ControllerCom_Connected(void)
{
    return ControllerCom_Configured() && (1U == g_deviceComposite->cdcVcom.startTransactions);
}

int ControllerCom_Available(void)
{
    if (!ControllerCom_Configured())
    {
        return 0;
    }
    return (int)rxUsed();
}

int ControllerCom_Read(uint8_t* buffer, int max)
{
    int count = 0;

    if ((NULL == buffer) || (max <= 0) || !ControllerCom_Configured())
    {
        return 0;
    }
    while ((count < max) && (s_rxTail != s_rxHead))
    {
        buffer[count++] = s_rxRing[s_rxTail];
        s_rxTail = (s_rxTail + 1U) % CONTROLLER_COM_RX_SIZE;
    }
    if (count > 0)
    {
        armReceive();
    }
    return count;
}

int ControllerCom_WriteAvailable(void)
{
    if (!ControllerCom_Connected())
    {
        return 0;
    }
    return (int)txFree();
}

int ControllerCom_Write(const uint8_t* buffer, int length)
{
    int count = 0;
    uint32_t room;

    if ((NULL == buffer) || (length <= 0) || !ControllerCom_Connected())
    {
        return 0;
    }
    room = txFree();
    while ((count < length) && ((uint32_t)count < room))
    {
        s_txRing[s_txHead] = buffer[count++];
        s_txHead = (s_txHead + 1U) % CONTROLLER_COM_TX_SIZE;
    }
    return count;
}

void ControllerCom_Flush(void)
{
    startSend();
}

#endif /* CONTROLLER_FW */
