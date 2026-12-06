#ifndef CONTROLLER_UI_INTERFACEDEFS_H_
#define CONTROLLER_UI_INTERFACEDEFS_H_

#include <stdint.h>

// Input ids and states of the controller UI. The values are the stock ones (core/interface/core/interfaceDefs.h)
// and equal the protocol's enum Key (docs/polyend/protocol.json); copied here so the controller does not include
// interfaceDefs.h, which pulls in the sequencer.

namespace stc
{

enum mtInterfaceButtonsDef : uint8_t
{
    interfaceButton0,
    interfaceButton1,
    interfaceButton2,
    interfaceButton3,
    interfaceButton4,
    interfaceButton5,
    interfaceButton6,
    interfaceButton7,

    interfaceButton8,
    interfaceButton9,
    interfaceButton10,
    interfaceButton11,
    interfaceButton12,

    interfaceButton13,
    interfaceButton14,
    interfaceButton15,
    interfaceButton16,
    interfaceButton17,

    interfaceButton18,
    interfaceButton19,
    interfaceButton20,
    interfaceButton21,
    interfaceButton22,

    interfaceButton23,
    interfaceButton24,
    interfaceButton25,
    interfaceButton26,
    interfaceButton27,

    interfaceButton28,
    interfaceButton29,
    interfaceButton30,
    interfaceButton31,
    interfaceButton32,

    interfaceButtonsCount // the OG has no Mini keys (33..43)
};

enum mtInterfaceButtonsFunctions : uint8_t
{
    interfaceButtonPlay = interfaceButton23,
    interfaceButtonCopy = interfaceButton24,
    interfaceButtonInsert = interfaceButton25,
    interfaceButtonUp = interfaceButton26,
    interfaceButtonDelete = interfaceButton27,

    interfaceButtonRec = interfaceButton28,
    interfaceButtonShift = interfaceButton29,
    interfaceButtonLeft = interfaceButton30,
    interfaceButtonDown = interfaceButton31,
    interfaceButtonRight = interfaceButton32,

    interfaceButtonParams = interfaceButton8,
    interfaceButtonPerformance = interfaceButton9,
    interfaceButtonFile = interfaceButton10,
    interfaceButtonConfig = interfaceButton11,
    interfaceButtonMaster = interfaceButton12,
    interfaceButtonSampleLoad = interfaceButton13,
    interfaceButtonSamplePlay = interfaceButton14,
    interfaceButtonSampleEdit = interfaceButton15,
    interfaceButtonSampleRec = interfaceButton16,
    interfaceButtonSong = interfaceButton17,
    interfaceButtonNote = interfaceButton18,
    interfaceButtonInstr = interfaceButton19,
    // Column keys 20 and 21. The stock enum names are crossed: key 20 is "Vol" = "Fx2" in the enum but drives
    // pattern column FX1 (protocol Key FX1 = 20, emulator key 'FX1'). Use the Column names in new code.
    interfaceButtonVol = interfaceButton20,
    interfaceButtonFx = interfaceButton21,
    interfaceButtonFx1 = interfaceButton21, // stock name, = key 21
    interfaceButtonFx2 = interfaceButton20, // stock name, = key 20
    interfaceButtonColumnFx1 = interfaceButton20,
    interfaceButtonColumnFx2 = interfaceButton21,
    interfaceButtonPattern = interfaceButton22,
};

enum mtInterfacePotsDef : uint8_t
{
    interfacePot0, // jog wheel
    interfacePotsCount
};

static constexpr uint8_t interfacePadsCount = 48; // 4 rows x 12, pad 0 = top left
static constexpr uint8_t interfacePadsPerRow = 12;

enum buttonStates : uint8_t
{
    buttonRelease = 0,
    buttonPress,
    buttonHold,
};

enum padStates : uint8_t
{
    padRelease = 0,
    padPress,
    padHold,
};

// Power button: 1 = pressed, 0 = released (platform PowerButtonCallback)
enum powerButtonStates : uint8_t
{
    powerButtonRelease = 0,
    powerButtonPress = 1,
};

} // namespace stc

#endif /* CONTROLLER_UI_INTERFACEDEFS_H_ */
