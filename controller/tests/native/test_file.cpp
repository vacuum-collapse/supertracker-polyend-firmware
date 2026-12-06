// Firmware update over the link (protocol 1.1): StcFileReceiver with an in-memory card, driven through the real
// link and model (FILE_BEGIN / FILE_DATA / FILE_END / FILE_ABORT frames in, FILE_STATUS frames out).
#include <cstring>
#include <map>
#include <string>

#include "TestMain.h"
#include "TestSupport.h"
#include "model/StcFileReceiver.h"

using namespace stc;
using namespace stctest;

namespace {

struct MemStore : FileStore {
    bool card = true;
    bool failWriteAt = false;
    size_t failAfter = 0;  // bytes written before write() fails (with failWriteAt)
    bool failRename = false;
    std::map<std::string, Bytes> files;  // "/Firmware/<name>"
    bool tempOpen = false, reading = false;
    size_t readPos = 0;
    int writes = 0;
    std::string dirMade;

    static std::string temp() { return std::string("/Firmware/") + FileReceiver::kTempName; }
    bool cardPresent() override { return card; }
    bool makeDir() override {
        dirMade = "/Firmware";
        return card;
    }
    bool tempExists() override { return files.count(temp()) != 0; }
    bool removeTemp() override {
        files.erase(temp());
        return true;
    }
    bool createTemp() override {
        if (!card) return false;
        files[temp()] = Bytes();
        tempOpen = true;
        return true;
    }
    bool write(const uint8_t* d, size_t n) override {
        if (!tempOpen) return false;
        Bytes& f = files[temp()];
        if (failWriteAt && f.size() + n > failAfter) return false;
        f.insert(f.end(), d, d + n);
        ++writes;
        return true;
    }
    void close() override {
        tempOpen = false;
        reading = false;
    }
    bool openTempRead() override {
        if (!tempExists()) return false;
        reading = true;
        readPos = 0;
        return true;
    }
    size_t read(uint8_t* buf, size_t max) override {
        if (!reading) return 0;
        const Bytes& f = files[temp()];
        size_t n = std::min(max, f.size() - readPos);
        memcpy(buf, f.data() + readPos, n);
        readPos += n;
        return n;
    }
    bool replace(const char* name) override {
        if (failRename || !tempExists()) return false;
        files["/Firmware/" + std::string(name)] = files[temp()];
        files.erase(temp());
        return true;
    }
};

Bytes hexImage(size_t approx) {
    std::string s;
    unsigned addr = 0;
    while (s.size() < approx) {
        char line[64];
        snprintf(line, sizeof line, ":10%04X00%032X%02X\r\n", addr & 0xFFFF, addr * 7u, (addr * 13u) & 0xFF);
        s += line;
        addr += 16;
    }
    s += ":00000001FF\r\n";
    return Bytes(s.begin(), s.end());
}

struct Rig {
    std::unique_ptr<Host> h = Host::make();
    MemStore store;
    FileReceiver rx{store, h->model.out};
    Rig() {
        h->model.setFileReceiver(&rx);
        h->hello();
        h->take();
    }
    // FILE_STATUS frames the device sent since the last call: (state, error, received)
    std::vector<std::tuple<int, int, uint32_t>> statuses() {
        h->poll();
        h->link.flush();
        std::vector<std::tuple<int, int, uint32_t>> out;
        for (auto& f : h->take()) {
            if (f.id != static_cast<uint8_t>(Msg::FILE_STATUS)) continue;
            const Bytes& p = f.payload;
            uint32_t rcv = p[2] | (p[3] << 8) | (p[4] << 16) | (static_cast<uint32_t>(p[5]) << 24);
            out.emplace_back(p[0], p[1], rcv);
        }
        return out;
    }
    void begin(const Bytes& img, const char* name, uint32_t crc, uint32_t size = 0xFFFFFFFF) {
        h->send("FILE_BEGIN", {I(1), I(size == 0xFFFFFFFF ? img.size() : size), I(crc), S(name)});
    }
    void chunk(uint32_t off, const Bytes& img, size_t len) {
        h->send("FILE_DATA", {I(off), B(Bytes(img.begin() + off, img.begin() + off + len))});
    }
    void sendAll(const Bytes& img) {
        for (uint32_t off = 0; off < img.size(); off += kFileChunk) {
            chunk(off, img, std::min<size_t>(kFileChunk, img.size() - off));
            h->poll();
        }
    }
    void finish(uint8_t action) {
        h->send("FILE_END", {I(action)});
        for (int i = 0; i < 2000 && rx.phase() != FileReceiver::Phase::IDLE; ++i) {
            h->poll();
            rx.poll();
        }
    }
};

int st(FileState s) { return static_cast<int>(s); }
int er(FileError e) { return static_cast<int>(e); }

}  // namespace

TEST(file_crc32_vectors) {
    const char* v = "123456789";
    CHECK_EQ(crc32Update(0, reinterpret_cast<const uint8_t*>(v), 9), 0xCBF43926u);
    CHECK_EQ(crc32Update(0, nullptr, 0), 0u);
    // chained = whole
    uint32_t c = crc32Update(0, reinterpret_cast<const uint8_t*>(v), 4);
    c = crc32Update(c, reinterpret_cast<const uint8_t*>(v) + 4, 5);
    CHECK_EQ(c, 0xCBF43926u);
    const char* q = "The quick brown fox jumps over the lazy dog";
    CHECK_EQ(crc32Update(0, reinterpret_cast<const uint8_t*>(q), strlen(q)), 0x414FA339u);
}

TEST(file_name_rule) {
    CHECK(FileReceiver::validName("PolyendTracker_STC_0.1.1.ptf"));
    CHECK(FileReceiver::validName("PolyendTrac.ptf"));
    CHECK(!FileReceiver::validName("PolyendTracker_STC_0.1.1.PTF"));
    CHECK(!FileReceiver::validName("Other_1.0.ptf"));
    CHECK(!FileReceiver::validName("PolyendTrac/../x.ptf"));
    CHECK(!FileReceiver::validName("PolyendTrac\\x.ptf"));
    CHECK(!FileReceiver::validName("PolyendTracker_STC_0.1.1_lon.ptf"));  // 32 characters
    CHECK(FileReceiver::validName("PolyendTracker_STC_0.1.1_lo.ptf"));    // 31
    CHECK(!FileReceiver::validName(""));
    CHECK(!FileReceiver::validName(nullptr));
}

TEST(file_transfer_store) {
    Rig r;
    Bytes img = hexImage(20000);
    uint32_t crc = crc32Update(0, img.data(), img.size());
    r.store.files["/Firmware/_stcup.tmp"] = Bytes(5, 1);  // a leftover of an interrupted transfer
    r.begin(img, "PolyendTracker_STC_9.9.9.ptf", crc);
    auto s = r.statuses();
    CHECK(s.size() == 1 && std::get<0>(s[0]) == st(FileState::READY));
    CHECK(r.store.files["/Firmware/_stcup.tmp"].empty());
    r.sendAll(img);
    s = r.statuses();
    size_t chunks = (img.size() + kFileChunk - 1) / kFileChunk;
    CHECK_EQ(s.size(), chunks);
    CHECK(std::get<0>(s.back()) == st(FileState::PROGRESS) && std::get<2>(s.back()) == img.size());
    CHECK(std::get<2>(s[0]) == kFileChunk);
    r.finish(0);
    s = r.statuses();
    CHECK(s.size() == 1 && std::get<0>(s[0]) == st(FileState::STORED) && std::get<2>(s[0]) == img.size());
    CHECK(r.store.files["/Firmware/PolyendTracker_STC_9.9.9.ptf"] == img);
    CHECK(!r.store.tempExists());
    CHECK(r.rx.takeStored());
    char name[40];
    CHECK(!r.rx.takeFlashRequest(name, sizeof name));  // STORE: no flash
    // the same name again (FLASH): replaced, flash requested once
    Bytes img2 = hexImage(3000);
    r.begin(img2, "PolyendTracker_STC_9.9.9.ptf", crc32Update(0, img2.data(), img2.size()));
    r.sendAll(img2);
    r.finish(1);
    s = r.statuses();
    CHECK(!s.empty() && std::get<0>(s.back()) == st(FileState::STORED));
    CHECK(r.store.files["/Firmware/PolyendTracker_STC_9.9.9.ptf"] == img2);
    CHECK(r.rx.takeFlashRequest(name, sizeof name) && std::string(name) == "PolyendTracker_STC_9.9.9.ptf");
    CHECK(!r.rx.takeFlashRequest(name, sizeof name));
}

TEST(file_transfer_errors) {
    Bytes img = hexImage(5000);
    uint32_t crc = crc32Update(0, img.data(), img.size());
    const char* nm = "PolyendTracker_X.ptf";
    {  // no card
        Rig r;
        r.store.card = false;
        r.begin(img, nm, crc);
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<0>(s[0]) == st(FileState::ERROR) && std::get<1>(s[0]) == er(FileError::NO_CARD));
        r.chunk(0, img, 100);  // ignored: no transfer
        CHECK(r.statuses().empty());
    }
    {  // bad names, wrong kind
        Rig r;
        for (const char* bad : {"x.ptf", "PolyendTrac/x.ptf", "PolyendTracker_STC_0.1.1_toolong_name.ptf"}) {
            r.begin(img, bad, crc);
            auto s = r.statuses();
            CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::BAD_NAME));
        }
        r.h->send("FILE_BEGIN", {I(7), I(img.size()), I(crc), S(nm)});
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::BAD_NAME));
        CHECK(r.store.files.empty());
    }
    {  // too large, empty
        Rig r;
        r.begin(img, nm, crc, kFileMaxSize + 1);
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::TOO_LARGE));
        r.begin(img, nm, crc, 0);
        s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::TOO_LARGE));
    }
    {  // wrong offset: SEQUENCE, the rest ignored, no file
        Rig r;
        r.begin(img, nm, crc);
        r.chunk(0, img, 1024);
        r.chunk(2048, img, 1024);
        r.chunk(1024, img, 1024);
        auto s = r.statuses();
        CHECK_EQ(s.size(), 3u);  // READY, PROGRESS 1024, ERROR SEQUENCE; the chunk after it is ignored
        CHECK(s.size() == 3 && std::get<0>(s[2]) == st(FileState::ERROR) && std::get<1>(s[2]) == er(FileError::SEQUENCE));
        CHECK(!r.store.tempExists() && r.store.files.size() == 0);
        CHECK(!r.rx.active());
    }
    {  // more bytes than announced
        Rig r;
        r.begin(img, nm, crc, 1500);
        r.chunk(0, img, 1024);
        r.chunk(1024, img, 1024);
        auto s = r.statuses();
        CHECK(s.size() == 3 && std::get<1>(s[2]) == er(FileError::TOO_LARGE) && !r.store.tempExists());
    }
    {  // CRC mismatch, short file
        Rig r;
        r.begin(img, nm, crc ^ 1);
        r.sendAll(img);
        r.statuses();
        r.finish(1);
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::CRC));
        CHECK(r.store.files.empty());
        char name[40];
        CHECK(!r.rx.takeFlashRequest(name, sizeof name));
        r.begin(img, nm, crc);
        r.chunk(0, img, 1024);
        r.statuses();
        r.finish(0);
        s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::CRC) && r.store.files.empty());
    }
    {  // not firmware (a text without the Intel HEX end record; binary)
        Rig r;
        Bytes txt(3000, 'a');
        txt[0] = ':';
        r.begin(txt, nm, crc32Update(0, txt.data(), txt.size()));
        r.sendAll(txt);
        r.statuses();
        r.finish(0);
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::NOT_FIRMWARE) && r.store.files.empty());
        Bytes bin = img;
        bin[0] = 'x';
        r.begin(bin, nm, crc32Update(0, bin.data(), bin.size()));
        r.sendAll(bin);
        r.statuses();
        r.finish(0);
        s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::NOT_FIRMWARE));
    }
    {  // SD write error mid-way, rename error
        Rig r;
        r.store.failWriteAt = true;
        r.store.failAfter = 2048;
        r.begin(img, nm, crc);
        r.sendAll(img);
        auto s = r.statuses();
        CHECK(s.size() == 4 && std::get<1>(s[3]) == er(FileError::WRITE) && !r.store.tempExists());
        r.store.failWriteAt = false;
        r.store.failRename = true;
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.statuses();
        r.finish(0);
        s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::WRITE) && !r.store.tempExists());
    }
    {  // BUSY; FILE_ABORT; FILE_END without a transfer
        Rig r;
        r.begin(img, nm, crc);
        r.chunk(0, img, 1024);
        r.begin(img, nm, crc);
        auto s = r.statuses();
        CHECK(s.size() == 3 && std::get<1>(s[2]) == er(FileError::BUSY) && r.rx.active());
        r.h->send("FILE_ABORT", {});
        r.h->poll();
        CHECK(!r.rx.active() && !r.store.tempExists());
        r.chunk(1024, img, 1024);
        CHECK(r.statuses().empty());
        r.h->send("FILE_END", {I(0)});
        s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::SEQUENCE));
    }
    {  // session lost mid-way (a new HELLO): dropped, temporary file deleted
        Rig r;
        r.begin(img, nm, crc);
        r.chunk(0, img, 1024);
        r.statuses();
        CHECK(r.store.tempExists());
        r.h->hello();
        r.h->take();
        CHECK(!r.rx.active() && !r.store.tempExists());
    }
    {  // FILE_ABORT after STORED for FLASH (before the countdown took it): CANCELLED, the file stays
        Rig r;
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.statuses();
        r.finish(1);
        r.statuses();
        r.h->send("FILE_ABORT", {});
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<0>(s[0]) == st(FileState::CANCELLED));
        char name[40];
        CHECK(!r.rx.takeFlashRequest(name, sizeof name));
        CHECK(r.store.files.count(std::string("/Firmware/") + nm) == 1);
        // with the countdown running (the request taken), FILE_ABORT is an event for the app
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.statuses();
        r.finish(1);
        r.statuses();
        CHECK(r.rx.takeFlashRequest(name, sizeof name));
        r.rx.takeAbortEvent();
        r.h->send("FILE_ABORT", {});
        r.h->poll();
        CHECK(r.rx.takeAbortEvent() && !r.rx.takeAbortEvent());
    }
    {  // FLASH requested without a card at FILE_END
        Rig r;
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.statuses();
        r.store.card = false;
        r.finish(1);
        auto s = r.statuses();
        CHECK(s.size() == 1 && std::get<1>(s[0]) == er(FileError::NO_CARD));
        char name[40];
        CHECK(!r.rx.takeFlashRequest(name, sizeof name));
    }
}

TEST(file_flash_request_lives_with_its_session) {
    // 0.1.2: a flash request never outlives the session (and transfer) that created it
    Bytes img = hexImage(3000);
    uint32_t crc = crc32Update(0, img.data(), img.size());
    const char* nm = "PolyendTracker_STC_9.9.9.ptf";
    char name[40];
    {  // stored for FLASH, then a new HELLO before the app took it: dropped, the session event says so once
        Rig r;
        r.rx.takeSessionLost();
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.finish(1);
        r.statuses();
        r.h->hello();
        r.h->take();
        CHECK(!r.rx.takeFlashRequest(name, sizeof name));
        CHECK(r.rx.takeSessionLost() && !r.rx.takeSessionLost());
        CHECK(!r.rx.takeAbortEvent());  // a session change is not the host's FILE_ABORT
        CHECK(r.store.files.count(std::string("/Firmware/") + nm) == 1);
    }
    {  // the countdown took it: a new HELLO is a session event (the app ends its countdown), no abort event
        Rig r;
        r.begin(img, nm, crc);
        r.sendAll(img);
        r.finish(1);
        r.statuses();
        CHECK(r.rx.takeFlashRequest(name, sizeof name));
        r.rx.takeSessionLost();
        r.h->hello();
        r.h->take();
        CHECK(r.rx.takeSessionLost());
        CHECK(!r.rx.takeAbortEvent());
    }
    {  // a FLASH request of a transfer that was aborted mid-way never appears
        Rig r;
        r.begin(img, nm, crc);
        r.chunk(0, img, kFileChunk);
        r.h->poll();
        r.h->send("FILE_ABORT", {});
        r.h->poll();
        r.h->send("FILE_END", {I(1)});
        for (int i = 0; i < 50; ++i) {
            r.h->poll();
            r.rx.poll();
        }
        CHECK(!r.rx.takeFlashRequest(name, sizeof name));
    }
}

TEST(file_malformed_frames_are_safe) {
    Rig r;
    Bytes img = hexImage(3000);
    // truncated FILE_BEGIN (no name), FILE_DATA without offset, FILE_END without action: no reply, no state
    r.h->sendFrame(static_cast<uint8_t>(Msg::FILE_BEGIN), Bytes{1, 0, 4, 0});
    r.h->sendFrame(static_cast<uint8_t>(Msg::FILE_DATA), Bytes{0, 0});
    r.h->sendFrame(static_cast<uint8_t>(Msg::FILE_END), Bytes{});
    auto s = r.statuses();
    CHECK(s.empty() || std::get<1>(s.back()) == er(FileError::SEQUENCE));  // no transfer: FILE_END never stores
    CHECK(!r.rx.active() && r.store.files.empty());
    // a FILE_DATA chunk larger than fileChunk: SEQUENCE
    uint32_t crc = crc32Update(0, img.data(), img.size());
    r.begin(img, "PolyendTrac_A.ptf", crc);
    r.chunk(0, img, 1500);
    s = r.statuses();
    CHECK(s.size() == 2 && std::get<1>(s[1]) == er(FileError::SEQUENCE) && !r.store.tempExists());
    // random payloads of every FILE_* message never crash and never leave a file behind but the temp of a READY
    std::mt19937 rng(77);
    for (int i = 0; i < 400; ++i) {
        uint8_t id = static_cast<uint8_t>(112 + rng() % 4);
        Bytes p(rng() % 40);
        for (auto& b : p) b = static_cast<uint8_t>(rng());
        r.h->sendFrame(id, p);
        r.h->poll();
        r.rx.poll();
    }
    r.h->send("FILE_ABORT", {});
    r.h->poll();
    CHECK(!r.rx.active() && !r.store.tempExists());
    for (auto& kv : r.store.files) CHECK(kv.first.rfind("/Firmware/PolyendTrac", 0) == 0);
}
