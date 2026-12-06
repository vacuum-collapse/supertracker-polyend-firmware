// Which Tracker this controller firmware is built for, and what differs between them for the controller.
// Chosen by the build (core/makefile: -DTRACKER_MINI for the Tracker Mini, -DPLATFORM_IMX for the Tracker+ and
// the Mini); without either define (the Original Tracker, and the native tests) it is the Original.
//
//   kDevice                 the device
//   kDeviceName             "Original Polyend Tracker", ... (Device screen)
//   kDeviceVersionSuffix    appended to the version in HELLO_ACK.fwVersion: "" (Original), "-plus", "-mini".
//                           The host reads the leading "x.y.z"; the suffix tells it which Tracker it talks to.
//   kFirmwarePrefix         the start of this device's firmware file names: what its boot loader's file list and
//                           the firmware receiver accept ("PolyendTrac", "TrackerPlus", "TrackerMini")
//   kDeviceHasPads          a pad grid with LEDs (HELLO_ACK caps PADS | LEDS); the Mini has none
#pragma once

#include <stdint.h>

namespace stc {

enum class Device : uint8_t { original = 0, plus = 1, mini = 2 };

#if defined(TRACKER_MINI)
constexpr Device kDevice = Device::mini;
constexpr const char* kDeviceName = "Polyend Tracker Mini";
constexpr const char* kDeviceVersionSuffix = "-mini";
constexpr const char* kFirmwarePrefix = "TrackerMini";
constexpr bool kDeviceHasPads = false;
#elif defined(PLATFORM_IMX)
constexpr Device kDevice = Device::plus;
constexpr const char* kDeviceName = "Polyend Tracker+";
constexpr const char* kDeviceVersionSuffix = "-plus";
constexpr const char* kFirmwarePrefix = "TrackerPlus";
constexpr bool kDeviceHasPads = true;
#else
constexpr Device kDevice = Device::original;
constexpr const char* kDeviceName = "Original Polyend Tracker";
constexpr const char* kDeviceVersionSuffix = "";
constexpr const char* kFirmwarePrefix = "PolyendTrac";
constexpr bool kDeviceHasPads = true;
#endif

}  // namespace stc
