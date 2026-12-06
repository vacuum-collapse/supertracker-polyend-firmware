#include "TestSupport.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "TestMain.h"
#include "link/StcCobs.h"
#include "link/StcFrame.h"

namespace stctest {

const LMsg* msgByName(const std::string& name) {
    for (int i = 0; i < kMsgCount; ++i)
        if (name == kMsgs[i].name) return &kMsgs[i];
    return nullptr;
}

const LMsg* msgById(uint8_t id) {
    for (int i = 0; i < kMsgCount; ++i)
        if (kMsgs[i].id == id) return &kMsgs[i];
    return nullptr;
}

const LStruct* structByName(const std::string& name) {
    for (int i = 0; i < kStructCount; ++i)
        if (name == kStructs[i].name) return &kStructs[i];
    return nullptr;
}

namespace {

int scalarSize(const std::string& t) {
    if (t == "u8" || t == "i8") return 1;
    if (t == "u16" || t == "i16") return 2;
    if (t == "u32" || t == "i32") return 4;
    return 0;
}

struct Enc {
    const Vals& vals;
    size_t pos = 0;
    Bytes& out;
    std::string err;

    const V* next(V::K k, const char* what) {
        if (pos >= vals.size()) {
            err = std::string("missing value for ") + what;
            return nullptr;
        }
        const V& v = vals[pos++];
        if (v.k != k) {
            err = std::string("wrong value kind for ") + what;
            return nullptr;
        }
        return &v;
    }

    bool field(const char* name, const std::string& type) {
        if (type.size() > 2 && type.compare(type.size() - 2, 2, "[]") == 0) {
            std::string base = type.substr(0, type.size() - 2);
            const V* c = next(V::INT, name);
            if (!c) return false;
            if (c->i < 0 || c->i > 255) {
                err = "array count out of range";
                return false;
            }
            out.push_back(static_cast<uint8_t>(c->i));
            const LStruct* st = structByName(base);
            for (int64_t e = 0; e < c->i; ++e) {
                if (st) {
                    for (int f = 0; f < st->count; ++f)
                        if (!field(st->fields[f].name, st->fields[f].type)) return false;
                } else if (!field(name, base)) {
                    return false;
                }
            }
            return true;
        }
        if (int n = scalarSize(type)) {
            const V* v = next(V::INT, name);
            if (!v) return false;
            uint64_t u = static_cast<uint64_t>(v->i);
            for (int k = 0; k < n; ++k) out.push_back(static_cast<uint8_t>(u >> (8 * k)));
            return true;
        }
        if (type == "str") {
            const V* v = next(V::STR, name);
            if (!v) return false;
            if (v->s.size() > 255) {
                err = "string too long";
                return false;
            }
            out.push_back(static_cast<uint8_t>(v->s.size()));
            out.insert(out.end(), v->s.begin(), v->s.end());
            return true;
        }
        if (type == "bytes") {
            const V* v = next(V::BYTES, name);
            if (!v) return false;
            out.insert(out.end(), v->b.begin(), v->b.end());
            return true;
        }
        err = "unknown type " + type;
        return false;
    }
};

std::string randomStr(std::mt19937& rng, int maxLen) {
    std::uniform_int_distribution<int> len(0, maxLen), ch(0x20, 0x7E);
    std::string s;
    int n = len(rng);
    for (int i = 0; i < n; ++i) s.push_back(static_cast<char>(ch(rng)));
    return s;
}

int64_t randomScalar(std::mt19937& rng, const std::string& t) {
    std::uniform_int_distribution<uint32_t> u32;
    uint32_t r = u32(rng);
    if (t == "u8") return r & 0xFF;
    if (t == "i8") return static_cast<int8_t>(r);
    if (t == "u16") return r & 0xFFFF;
    if (t == "i16") return static_cast<int16_t>(r);
    if (t == "u32") return r;
    return static_cast<int32_t>(r);
}

void randomField(std::mt19937& rng, const std::string& type, Vals& out, int maxArray) {
    if (type.size() > 2 && type.compare(type.size() - 2, 2, "[]") == 0) {
        std::string base = type.substr(0, type.size() - 2);
        std::uniform_int_distribution<int> cnt(0, maxArray);
        int n = cnt(rng);
        out.push_back(I(n));
        const LStruct* st = structByName(base);
        for (int e = 0; e < n; ++e) {
            if (st)
                for (int f = 0; f < st->count; ++f) randomField(rng, st->fields[f].type, out, maxArray);
            else
                randomField(rng, base, out, maxArray);
        }
        return;
    }
    if (scalarSize(type)) {
        out.push_back(I(randomScalar(rng, type)));
    } else if (type == "str") {
        out.push_back(S(randomStr(rng, 30)));
    } else if (type == "bytes") {
        std::uniform_int_distribution<int> len(0, 200), by(0, 255);
        Bytes b(len(rng));
        for (auto& x : b) x = static_cast<uint8_t>(by(rng));
        out.push_back(B(b));
    }
}

}  // namespace

bool encodeGeneric(const LMsg& m, const Vals& vals, Bytes& out, std::string* err) {
    out.clear();
    Enc e{vals, 0, out, {}};
    for (int i = 0; i < m.count; ++i) {
        if (!e.field(m.fields[i].name, m.fields[i].type)) {
            if (err) *err = std::string(m.name) + ": " + e.err;
            return false;
        }
    }
    if (e.pos != vals.size()) {
        if (err) *err = std::string(m.name) + ": too many values";
        return false;
    }
    return true;
}

Bytes enc(const char* msgName, const Vals& vals) {
    const LMsg* m = msgByName(msgName);
    if (!m) {
        std::printf("enc: unknown message %s\n", msgName);
        std::abort();
    }
    Bytes out;
    std::string err;
    if (!encodeGeneric(*m, vals, out, &err)) {
        std::printf("enc: %s\n", err.c_str());
        std::abort();
    }
    return out;
}

Vals randomVals(const LMsg& m, std::mt19937& rng, int maxArray) {
    Vals v;
    for (int i = 0; i < m.count; ++i) randomField(rng, m.fields[i].type, v, maxArray);
    return v;
}

// ---- fake port ----

stc::StcTransport FakePort::transport() {
    stc::StcTransport t;
    t.ctx = this;
    t.read = [](void* ctx, uint8_t* buf, int max) -> int {
        auto* p = static_cast<FakePort*>(ctx);
        int n = 0;
        int lim = p->readChunk > 0 && p->readChunk < max ? p->readChunk : max;
        while (n < lim && !p->toDevice.empty()) {
            buf[n++] = p->toDevice.front();
            p->toDevice.pop_front();
        }
        return n;
    };
    t.write = [](void* ctx, const uint8_t* buf, int len) -> int {
        auto* p = static_cast<FakePort*>(ctx);
        int n = len;
        if (p->writeBudget >= 0) {
            if (n > p->writeBudget) n = p->writeBudget;
            p->writeBudget -= n;
        }
        p->fromDevice.insert(p->fromDevice.end(), buf, buf + n);
        return n;
    };
    t.writeAvailable = [](void* ctx) -> int {
        auto* p = static_cast<FakePort*>(ctx);
        int a = 1 << 20;
        if (p->chunkLimit >= 0 && p->chunkLimit < a) a = p->chunkLimit;
        if (p->writeBudget >= 0 && p->writeBudget < a) a = p->writeBudget;
        return a;
    };
    return t;
}

std::vector<Frame> parseFrames(const Bytes& stream) {
    std::vector<Frame> frames;
    Bytes cur;
    for (uint8_t b : stream) {
        if (b != 0) {
            cur.push_back(b);
            continue;
        }
        if (cur.empty()) continue;
        Frame f;
        uint8_t body[stc::kMaxFrameBody + 8];
        int n = stc::cobsDecode(cur.data(), cur.size(), body, sizeof body);
        if (n >= 4) {
            stc::FrameView v;
            if (stc::frameParse(body, static_cast<size_t>(n), v) == stc::FrameStatus::OK) {
                f.ok = true;
                f.id = v.id;
                f.seq = v.seq;
                f.payload.assign(v.payload, v.payload + v.len);
            }
        }
        frames.push_back(f);
        cur.clear();
    }
    return frames;
}

// ---- host ----

Host::Host() {
    stc::DeviceInfo info{stc::Caps::PADS | stc::Caps::JOG, 0xA1B2C3D4u, "0.1.0", "test"};
    link.begin(port.transport(), info);
    model.init(&link);
    link.setHandler(&bridge);
}

uint8_t Host::msgById0(const char* name) {
    const LMsg* m = msgByName(name);
    if (!m) {
        std::printf("unknown message %s\n", name);
        std::abort();
    }
    return m->id;
}

void Host::sendFrame(uint8_t id, const Bytes& payload, int seqOverride) {
    uint8_t s = seqOverride >= 0 ? static_cast<uint8_t>(seqOverride) : seq;
    if (id == static_cast<uint8_t>(stc::Msg::HELLO)) s = seqOverride >= 0 ? s : 0;
    Bytes wire(stc::frameMaxWire(payload.size()) + 4);
    size_t n = stc::frameEncode(id, s, payload.data(), payload.size(), wire.data(), wire.size());
    wire.resize(n);
    sendBytes(wire);
    seq = static_cast<uint8_t>(s + 1);
}

void Host::poll(uint32_t advanceMs) {
    now += advanceMs;
    link.poll(now);
    model.tick(now);
    link.flush();
}

void Host::hello(uint8_t major, uint8_t minor) {
    sendFrame(static_cast<uint8_t>(stc::Msg::HELLO), enc("HELLO", {I(major), I(minor), S("SuperTracker"), S("0.9")}));
    poll();
}

std::vector<Frame> Host::take() {
    auto f = parseFrames(port.fromDevice);
    port.fromDevice.clear();
    return f;
}

Frame Host::only(const std::vector<Frame>& frames, stc::Msg id) {
    Frame r;
    int n = 0;
    for (auto& f : frames)
        if (f.ok && f.id == static_cast<uint8_t>(id)) {
            r = f;
            ++n;
        }
    if (n != 1)
        reportFailure(__FILE__, __LINE__,
                      std::string("expected exactly one ") + stc::msgName(static_cast<uint8_t>(id)) + ", got " +
                          std::to_string(n));
    return r;
}

int Host::count(const std::vector<Frame>& frames, stc::Msg id) {
    int n = 0;
    for (auto& f : frames)
        if (f.ok && f.id == static_cast<uint8_t>(id)) ++n;
    return n;
}

std::string hex(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (uint8_t x : b) {
        s.push_back(d[x >> 4]);
        s.push_back(d[x & 15]);
    }
    return s;
}

}  // namespace stctest
