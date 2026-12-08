#ifndef CONTROLLER_APP_PROJECTIMPORT_H_
#define CONTROLLER_APP_PROJECTIMPORT_H_

#include "model/StcDevice.h"

class Platform;

namespace stc
{

// Project import and card files (protocol 1.7; README "Project import", "Card files"): the device side around
// the portable ProjectReader (model/StcProjectReader.h) and CardFiles (model/StcCardFiles.h): the SD card through
// Platform::getFileSystem(), read only, and their polling from the main loop. Only a build with kDeviceHasProjectImport (the Original Tracker) has a reader:
// on the others begin() and update() do nothing, TP_* messages are ignored and the reader is not linked.
class ProjectImport
{
  public:
    void begin(Platform* platform); // after the model's init(): attaches the reader to the model
    void update();                  // every main-loop pass
    bool active() const;            // a project is open or being opened
};

extern ProjectImport projectImport;

} // namespace stc

#endif /* CONTROLLER_APP_PROJECTIMPORT_H_ */
