// Test support: a generic encoder driven by the generated layout table (StcLayoutGen.h), random field values,
// a fake transport and a scripted host that talks to a real StcLink + StcModel.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "StcLayoutGen.h"
#include "link/StcLink.h"
#include "model/StcModel.h"

namespace stctest {

using Bytes = std::vector<uint8_t>;

// One field value in layout order. Arrays are flattened: the count (INT) then the elements' fields.
struct V {
    enum K { INT, STR, BYTES } k;
    int64_t i = 0;
    std::string s;
    Bytes b;
};
using Vals = std::vector<V>;
inline V I(int64_t v) { return V{V::INT, v, {}, {}}; }
inline V S(const std::string& s) { return V{V::STR, 0, s, {}}; }
inline V B(const Bytes& b) { return V{V::BYTES, 0, {}, b}; }

const LMsg* msgByName(const std::string& name);
const LMsg* msgById(uint8_t id);
const LStruct* structByName(const std::string& name);

// Encodes vals by the message layout. Returns false (and a message in err) if the values do not match it.
bool encodeGeneric(const LMsg& m, const Vals& vals, Bytes& out, std::string* err = nullptr);
Bytes enc(const char* msgName, const Vals& vals);  // aborts the test run on a layout mismatch

// Random values for a message (strings printable, arrays small enough to fit in maxPayload).
Vals randomVals(const LMsg& m, std::mt19937& rng, int maxArray = 6);

// Fake serial port.
struct FakePort {
    std::deque<uint8_t> toDevice;
    Bytes fromDevice;
    int writeBudget = -1;  // bytes write() accepts in total before it returns 0 (-1 = unlimited)
    int chunkLimit = -1;   // writeAvailable() reports at most this (-1 = unlimited)
    int readChunk = -1;    // read() returns at most this many bytes per call

    stc::StcTransport transport();
};

struct Frame {
    uint8_t id = 0, seq = 0;
    Bytes payload;
    bool ok = false;  // COBS + CRC fine
};
// Splits a device byte stream into frames (empty frames skipped).
std::vector<Frame> parseFrames(const Bytes& stream);

// A scripted host around a real link and model.
struct Host {
    FakePort port;
    stc::StcLink link;
    stc::StcModel model;
    stc::StcModelBridge bridge{&model};
    uint8_t seq = 0;
    uint32_t now = 1000;

    Host();  // begin + init + setHandler
    static std::unique_ptr<Host> make() { return std::make_unique<Host>(); }

    void sendBytes(const Bytes& b) { port.toDevice.insert(port.toDevice.end(), b.begin(), b.end()); }
    void sendFrame(uint8_t id, const Bytes& payload, int seqOverride = -1);
    void send(const char* msgName, const Vals& vals) { sendFrame(msgById0(msgName), enc(msgName, vals)); }
    void poll(uint32_t advanceMs = 1);  // advance time, poll the link, tick the model
    void hello(uint8_t major = 1, uint8_t minor = 0);
    std::vector<Frame> take();  // frames the device sent since the last take()
    // The payload of the single frame with this id among `frames` (fails the test if not exactly one).
    static Frame only(const std::vector<Frame>& frames, stc::Msg id);
    static int count(const std::vector<Frame>& frames, stc::Msg id);

private:
    static uint8_t msgById0(const char* name);
};

std::string hex(const Bytes& b);

}  // namespace stctest
