#ifndef CONTROLLER_APP_VERSION_H_
#define CONTROLLER_APP_VERSION_H_

// Controller firmware version, from version.mk (CONTROLLER_VER_*) through the makefiles
#ifndef CONTROLLER_VER_MAJOR
#define CONTROLLER_VER_MAJOR 0
#endif
#ifndef CONTROLLER_VER_MINOR
#define CONTROLLER_VER_MINOR 0
#endif
#ifndef CONTROLLER_VER_PATCH
#define CONTROLLER_VER_PATCH 0
#endif

#define CONTROLLER_STR2(x) #x
#define CONTROLLER_STR(x)  CONTROLLER_STR2(x)

#define CONTROLLER_VERSION_STRING                                                                                \
    CONTROLLER_STR(CONTROLLER_VER_MAJOR) "." CONTROLLER_STR(CONTROLLER_VER_MINOR) "." CONTROLLER_STR(CONTROLLER_VER_PATCH)

// The version as HELLO_ACK.fwVersion reports it: the version, then the device suffix of model/StcDevice.h
// ("0.1.8" on the Original Tracker, "0.1.8-plus", "0.1.8-mini").
#if defined(TRACKER_MINI)
#define CONTROLLER_LINK_VERSION_STRING CONTROLLER_VERSION_STRING "-mini"
#elif defined(PLATFORM_IMX)
#define CONTROLLER_LINK_VERSION_STRING CONTROLLER_VERSION_STRING "-plus"
#else
#define CONTROLLER_LINK_VERSION_STRING CONTROLLER_VERSION_STRING
#endif

#endif /* CONTROLLER_APP_VERSION_H_ */
