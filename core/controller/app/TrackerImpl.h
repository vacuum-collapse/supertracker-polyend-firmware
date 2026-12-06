#ifndef CONTROLLER_APP_TRACKERIMPL_H_
#define CONTROLLER_APP_TRACKERIMPL_H_

#include "Tracker.h"

// SuperTracker controller build: this header stands in for core/source/TrackerImpl.h (core/makefile puts
// core/controller/app first on the include path). It keeps the same class name and the two members the shared
// display code uses (TrackerImpl::getInstance()->getPlatform(), in display.cpp and snapshots.cpp), so those
// files compile unchanged without the audio engine.
class TrackerImpl final : public Tracker
{
  public:
    virtual void init(Platform* platform) override;
    virtual void update() override;
    // no audio engine: the platform starts no audio DMA, so these are never called
    virtual void updateAudioBuffers(void* left, void* right, int length) override;
    virtual void updateInputAudioBuffers(void* dataI2s, void* dataUsb, int length) override;
    virtual void (*getStartDisplayFunc())(Platform*) override;

    static TrackerImpl* getInstance();
    virtual Platform* getPlatform() override;

  protected:
    Platform* platform = nullptr;
};

#endif /* CONTROLLER_APP_TRACKERIMPL_H_ */
