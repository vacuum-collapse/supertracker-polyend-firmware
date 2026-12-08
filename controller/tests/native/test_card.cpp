// Card files (protocol 1.7, CARD_DIR_REQ / CARD_DIR / CARD_READ / CARD_DATA): StcCardFiles on a folder of this
// computer that stands for the card, driven through the real link and model.
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "DiskCard.h"
#include "TestMain.h"
#include "TestSupport.h"
#include "model/StcCardFiles.h"
#include "model/StcTrackerFormat.h"

using namespace stc;
using namespace stctest;
namespace fs = std::filesystem;
using stc::tp::rd16;
using stc::tp::rd32;

namespace {

Bytes content(size_t n, unsigned seed) {
    Bytes b(n);
    for (size_t i = 0; i < n; ++i) b[i] = static_cast<uint8_t>((i * 31 + seed * 7 + (i >> 8)) & 0xFF);
    return b;
}

struct CardRig {
    fs::path root;
    std::unique_ptr<DiskCard> disk;
    CardFilesState state{};
    std::unique_ptr<Host> h = Host::make();
    std::unique_ptr<CardFiles> files;
    uint16_t nextReq = 300;

    CardRig() {
        static int n = 0;
        root = fs::temp_directory_path() / ("stc-card-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
        fs::remove_all(root);
        fs::create_directories(root);
        disk = std::make_unique<DiskCard>(root.string());
        files = std::make_unique<CardFiles>(*disk, &h->model.out, state);
        h->model.setCardHandler(files.get());
        h->hello(1, 7);
        h->take();
    }
    ~CardRig() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void dir(const std::string& p) { fs::create_directories(root / p); }
    void file(const std::string& p, const Bytes& b) {
        fs::create_directories((root / p).parent_path());
        std::ofstream f(root / p, std::ios::binary);
        f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    }
    std::vector<Frame> pump(int passes = 1) {
        std::vector<Frame> all;
        for (int i = 0; i < passes; ++i) {
            h->poll();
            files->poll();
            h->link.flush();
            auto f = h->take();
            all.insert(all.end(), f.begin(), f.end());
        }
        return all;
    }
    struct Entry {
        bool dir;
        uint32_t size;
        std::string name;
        bool operator==(const Entry& o) const { return dir == o.dir && size == o.size && name == o.name; }
    };
    struct Dir {
        bool got = false;
        uint16_t req = 0, start = 0, total = 0;
        uint8_t status = 0xFF;
        std::vector<Entry> entries;
    };
    static Dir parseDir(const Frame& f) {
        Dir d;
        const Bytes& p = f.payload;
        d.got = true;
        d.req = rd16(p.data());
        d.start = rd16(p.data() + 2);
        d.total = rd16(p.data() + 4);
        d.status = p[6];
        size_t at = 8;
        for (int i = 0; i < p[7]; ++i) {
            Entry e;
            e.dir = (p[at] & 1) != 0;
            e.size = rd32(p.data() + at + 1);
            e.name.assign(reinterpret_cast<const char*>(p.data() + at + 6), p[at + 5]);
            at += 6 + p[at + 5];
            d.entries.push_back(e);
        }
        CHECK_EQ(at, p.size());
        return d;
    }
    Dir list(const std::string& path, uint16_t start) {
        uint16_t req = nextReq++;
        h->send("CARD_DIR_REQ", {I(req), I(start), S(path)});
        Dir d;
        for (const Frame& f : pump(2))
            if (f.id == static_cast<uint8_t>(Msg::CARD_DIR)) {
                CHECK(!d.got);
                d = parseDir(f);
                CHECK(f.ok);
                CHECK_EQ(d.req, req);
                CHECK_EQ(d.start, start);
            }
        CHECK(d.got);
        return d;
    }
    // the whole folder as a host reads it
    std::vector<Entry> listAll(const std::string& path, int* messages = nullptr) {
        std::vector<Entry> all;
        uint16_t total = 0;
        int n = 0;
        do {
            Dir d = list(path, static_cast<uint16_t>(all.size()));
            CHECK_EQ(d.status, 0);
            CHECK(d.entries.size() <= kMaxListItemsPerMessage);
            total = d.total;
            ++n;
            if (d.entries.empty()) break;
            all.insert(all.end(), d.entries.begin(), d.entries.end());
        } while (all.size() < total);
        CHECK_EQ(all.size(), total);
        if (messages) *messages = n;
        return all;
    }
    struct Data {
        bool got = false;
        uint16_t req = 0;
        uint32_t offset = 0, total = 0;
        uint8_t status = 0xFF;
        Bytes data;
    };
    static Data parseData(const Frame& f) {
        Data d;
        const uint8_t* p = f.payload.data();
        d.got = true;
        d.req = rd16(p);
        d.offset = rd32(p + 2);
        d.total = rd32(p + 6);
        d.status = p[10];
        d.data.assign(f.payload.begin() + 11, f.payload.end());
        return d;
    }
    Data read(const std::string& path, uint32_t offset) {
        uint16_t req = nextReq++;
        h->send("CARD_READ", {I(req), I(offset), S(path)});
        Data d;
        for (const Frame& f : pump(2))
            if (f.id == static_cast<uint8_t>(Msg::CARD_DATA)) {
                CHECK(!d.got);
                d = parseData(f);
                CHECK_EQ(d.req, req);
                CHECK_EQ(d.offset, offset);
            }
        CHECK(d.got);
        return d;
    }
    // a file from offset 0 upwards with `window` requests in flight
    Bytes fetch(const std::string& path, int window = 4) {
        Data first = read(path, 0);
        CHECK_EQ(first.status, 0);
        if (first.status != 0) return {};
        Bytes all(first.total);
        std::copy(first.data.begin(), first.data.end(), all.begin());
        size_t got = first.data.size();
        uint32_t next = static_cast<uint32_t>(got);
        std::map<uint16_t, uint32_t> flight;
        int idle = 0;
        while (got < all.size() && idle < 50) {
            while (static_cast<int>(flight.size()) < window && next < all.size()) {
                uint16_t req = nextReq++;
                h->send("CARD_READ", {I(req), I(next), S(path)});
                flight[req] = next;
                next += kImportChunk;
            }
            ++idle;
            for (const Frame& f : pump()) {
                if (f.id != static_cast<uint8_t>(Msg::CARD_DATA)) continue;
                Data d = parseData(f);
                CHECK(flight.count(d.req) == 1);
                CHECK_EQ(d.offset, flight[d.req]);
                CHECK_EQ(d.status, 0);
                CHECK_EQ(d.total, all.size());
                CHECK_EQ(d.data.size(), std::min<size_t>(kImportChunk, all.size() - d.offset));
                std::copy(d.data.begin(), d.data.end(), all.begin() + d.offset);
                got += d.data.size();
                flight.erase(d.req);
                idle = 0;
            }
        }
        CHECK_EQ(got, all.size());
        return all;
    }
};

using E = CardRig::Entry;
const uint8_t kOk = 0, kNoCard = 1, kNotFound = 2, kWrongKind = 3, kReadError = 4, kBadOffset = 5, kBusy = 6;

}  // namespace

TEST(card_messages_reach_the_handler) {
    struct Rec : CardHandler {
        std::string log;
        void cardDirReq(uint16_t req, uint16_t start, const char* path) override {
            log += "dir " + std::to_string(req) + " " + std::to_string(start) + " '" + path + "';";
        }
        void cardRead(uint16_t req, uint32_t offset, const char* path) override {
            log += "read " + std::to_string(req) + " " + std::to_string(offset) + " '" + path + "';";
        }
        void cardSessionLost() override { log += "lost;"; }
    } rec;
    auto h = Host::make();
    h->hello(1, 7);
    h->take();
    // without a handler (a device without CARD_FILES) the messages are ignored
    h->send("CARD_DIR_REQ", {I(1), I(0), S("/")});
    h->send("CARD_READ", {I(2), I(0), S("/a.wav")});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    CHECK_EQ(h->model.counters.malformed, 0u);
    h->model.setCardHandler(&rec);
    h->send("CARD_DIR_REQ", {I(40000), I(48), S("/Samples/My Kit")});
    h->send("CARD_READ", {I(7), I(0xABCDEF01u), S("/Samples/kick 01.wav")});
    h->poll();
    CHECK_STR(rec.log, "dir 40000 48 '/Samples/My Kit';read 7 2882400001 '/Samples/kick 01.wav';");
    rec.log.clear();
    h->sendFrame(static_cast<uint8_t>(Msg::CARD_READ), {1, 0, 2});
    h->sendFrame(static_cast<uint8_t>(Msg::CARD_DIR_REQ), {1, 0, 0, 0, 5, 'a'});  // the string is cut short
    h->poll();
    CHECK_STR(rec.log, "");
    CHECK_EQ(h->model.counters.malformed, 2u);
    h->hello(1, 7);
    CHECK_STR(rec.log, "lost;lost;");
}

TEST(card_names_and_order) {
    CHECK(CardFiles::validPath("/"));
    CHECK(CardFiles::validPath("/Samples"));
    CHECK(CardFiles::validPath("/Samples/My Kit 1/kick 01.wav"));
    CHECK(CardFiles::validPath("/.hidden/x"));
    CHECK(!CardFiles::validPath(""));
    CHECK(!CardFiles::validPath(nullptr));
    CHECK(!CardFiles::validPath("Samples"));
    CHECK(!CardFiles::validPath("/Samples/"));
    CHECK(!CardFiles::validPath("//Samples"));
    CHECK(!CardFiles::validPath("/a//b"));
    CHECK(!CardFiles::validPath("/a/../b"));
    CHECK(!CardFiles::validPath("/.."));
    CHECK(!CardFiles::validPath("/a/."));
    CHECK(!CardFiles::validPath("/a\\b"));
    CHECK(!CardFiles::validPath("/caf\xC3\xA9"));
    CHECK(CardFiles::validPath(("/" + std::string(199, 'a')).c_str()));
    CHECK(!CardFiles::validPath(("/" + std::string(200, 'a')).c_str()));
    CHECK(CardFiles::listedName("kick 01.wav"));
    CHECK(CardFiles::listedName(std::string(60, 'n').c_str()));
    CHECK(!CardFiles::listedName(std::string(61, 'n').c_str()));
    CHECK(!CardFiles::listedName(".DS_Store"));
    CHECK(!CardFiles::listedName("._kick.wav"));
    CHECK(!CardFiles::listedName("caf\xC3\xA9.wav"));
    CHECK(!CardFiles::listedName(""));
    CHECK(CardFiles::compareEntries(true, "zz", false, "aa") < 0);  // folders first
    CHECK(CardFiles::compareEntries(false, "aa", true, "zz") > 0);
    CHECK(CardFiles::compareEntries(false, "Kick", false, "hat") > 0);
    CHECK(CardFiles::compareEntries(false, "a", false, "a") == 0);
    CHECK(CardFiles::compareEntries(false, "A", false, "a") < 0);
    CHECK(CardFiles::compareEntries(true, "ab", true, "abc") < 0);
}

TEST(card_list_order_and_filters) {
    CardRig r;
    r.dir("Samples/Drums");
    r.dir("Samples/bass loops");
    r.dir("Samples/.Trashes");
    r.file("Samples/kick 01.wav", content(1234, 1));
    r.file("Samples/Hat.WAV", content(10, 2));
    r.file("Samples/zap.txt", content(0, 3));
    r.file("Samples/alpha.pti", content(70000, 4));
    r.file("Samples/._kick 01.wav", content(5, 5));
    r.file("Samples/caf\xC3\xA9.wav", content(5, 6));
    r.file("Samples/" + std::string(56, 'n') + ".wav", content(7, 7));   // 60 characters: listed
    r.file("Samples/" + std::string(57, 'm') + ".wav", content(7, 8));   // 61: left out
    r.disk->showDotFiles = true;  // a card gives dot files that are not hidden: the filter is the firmware's
    int messages = 0;
    auto got = r.listAll("/Samples", &messages);
    std::vector<E> want = {{true, 0, "bass loops"},      {true, 0, "Drums"},      {false, 70000, "alpha.pti"},
                           {false, 10, "Hat.WAV"},       {false, 1234, "kick 01.wav"},
                           {false, 7, std::string(56, 'n') + ".wav"},              {false, 0, "zap.txt"}};
    CHECK(got == want);
    CHECK_EQ(messages, 1);
    // the root, and an empty folder
    auto root = r.listAll("/");
    CHECK(root == std::vector<E>({{true, 0, "Samples"}}));
    CardRig::Dir d = r.list("/Samples/Drums", 0);
    CHECK(d.status == kOk && d.total == 0 && d.entries.empty());
    d = r.list("/Samples/Drums", 5);
    CHECK(d.status == kOk && d.total == 0 && d.entries.empty());
}

TEST(card_list_in_pages) {
    CardRig r;
    std::vector<E> want;
    for (int i = 0; i < 30; ++i) {
        char n[32];
        std::snprintf(n, sizeof n, "%s %02d", i % 2 ? "Kit" : "loops", (i * 7) % 30);
        r.dir(std::string("Big/") + n);
        want.push_back({true, 0, n});
    }
    for (int i = 0; i < 70; ++i) {
        char n[40];
        std::snprintf(n, sizeof n, "%s %03d.wav", i % 3 == 0 ? "Snare" : i % 3 == 1 ? "kick" : "hat", (i * 11) % 70);
        r.file(std::string("Big/") + n, content(static_cast<size_t>(i) * 3, static_cast<unsigned>(i)));
        want.push_back({false, static_cast<uint32_t>(i) * 3, n});
    }
    std::sort(want.begin(), want.end(), [](const E& a, const E& b) {
        return CardFiles::compareEntries(a.dir, a.name.c_str(), b.dir, b.name.c_str()) < 0;
    });
    CHECK(want[0].dir && want[29].dir && !want[30].dir);
    int messages = 0;
    r.disk->dirOpens = 0;
    auto got = r.listAll("/Big", &messages);
    CHECK(got == want);
    CHECK_EQ(messages, 5);            // 100 entries, 24 per message
    CHECK_EQ(r.disk->dirOpens, 5);    // going on from the last message: one pass over the folder each
    // any start, in any order; a page that crosses from folders to files
    for (uint16_t start : {50, 0, 99, 24, 7, 29, 96, 48}) {
        CardRig::Dir d = r.list("/Big", start);
        CHECK_EQ(d.status, kOk);
        CHECK_EQ(d.total, 100);
        CHECK(!d.entries.empty() && d.entries.size() <= std::min<size_t>(kMaxListItemsPerMessage, 100 - start));
        for (size_t i = 0; i < d.entries.size(); ++i) CHECK(d.entries[i] == want[start + i]);
    }
    CardRig::Dir d = r.list("/Big", 100);
    CHECK(d.status == kOk && d.total == 100 && d.entries.empty());
    // the next page of another folder does not use this folder's place
    r.dir("Other");
    for (int i = 0; i < 30; ++i) r.file("Other/f" + std::to_string(100 + i) + ".wav", content(1, 0));
    CHECK_EQ(r.list("/Big", 0).entries.size(), 24u);
    d = r.list("/Other", 24);
    CHECK_EQ(d.entries.size(), 6u);
    CHECK_STR(d.entries[0].name, "f124.wav");
}

TEST(card_list_errors) {
    CardRig r;
    r.dir("Samples");
    r.file("Samples/kick.wav", content(100, 1));
    CHECK_EQ(r.list("/Nothing", 0).status, kNotFound);
    CHECK_EQ(r.list("/Samples/Nothing/deeper", 0).status, kNotFound);
    CHECK_EQ(r.list("/Samples/kick.wav", 0).status, kWrongKind);  // a file
    CHECK_EQ(r.list("Samples", 0).status, kNotFound);             // not absolute
    CHECK_EQ(r.list("/Samples/..", 0).status, kNotFound);
    CHECK_EQ(r.list("/Samples/", 0).status, kNotFound);
    CHECK_EQ(r.list("/" + std::string(220, 'a'), 0).status, kNotFound);  // longer than a path may be
    CardRig::Dir d = r.list("/Nothing", 3);
    CHECK(d.total == 0 && d.entries.empty());
    r.disk->present = false;
    CHECK_EQ(r.list("/Samples", 0).status, kNoCard);
    r.disk->present = true;
    CHECK_EQ(r.list("/Samples", 0).status, kOk);
}

TEST(card_read_files) {
    CardRig r;
    Bytes big = content(300000, 9), small = content(700, 10), exact = content(2048, 11);
    r.file("Samples/My Kit 1/long loop.wav", big);
    r.file("Samples/small.wav", small);
    r.file("Samples/exact.bin", exact);
    r.file("Samples/empty.wav", {});
    r.disk->opens = 0;
    CHECK(r.fetch("/Samples/My Kit 1/long loop.wav") == big);
    CHECK_EQ(r.disk->opens, 1);  // the file stays open between the requests
    CHECK(r.fetch("/Samples/small.wav") == small);
    CHECK(r.fetch("/Samples/exact.bin") == exact);
    CHECK_EQ(r.disk->opens, 3);
    CardRig::Data e = r.read("/Samples/empty.wav", 0);
    CHECK(e.status == kOk && e.total == 0 && e.data.empty());
    // repeated, out of order, odd offsets
    const std::string p = "/Samples/My Kit 1/long loop.wav";
    r.disk->opens = 0;
    for (uint32_t off : {299999u, 0u, 1u, 1023u, 1024u, 150000u, 150000u, 77u, 299500u}) {
        CardRig::Data d = r.read(p, off);
        CHECK_EQ(d.status, kOk);
        CHECK_EQ(d.total, big.size());
        CHECK_EQ(d.data.size(), std::min<size_t>(kImportChunk, big.size() - off));
        CHECK(std::equal(d.data.begin(), d.data.end(), big.begin() + off));
    }
    CHECK_EQ(r.disk->opens, 1);
    // two files in turn: each change opens
    r.read("/Samples/small.wav", 0);
    r.read(p, 5);
    CHECK_EQ(r.disk->opens, 3);
    // a listing in between leaves the file open
    CHECK_EQ(r.list("/Samples", 0).status, kOk);
    CHECK_EQ(r.read(p, 2048).status, kOk);
    CHECK_EQ(r.disk->opens, 3);
}

TEST(card_read_errors) {
    CardRig r;
    Bytes data = content(5000, 3);
    r.file("Samples/a.wav", data);
    r.dir("Samples/Kit");
    CHECK_EQ(r.read("/Samples/none.wav", 0).status, kNotFound);
    CHECK_EQ(r.read("/None/a.wav", 0).status, kNotFound);
    CHECK_EQ(r.read("/Samples/Kit", 0).status, kWrongKind);  // a folder
    CHECK_EQ(r.read("/", 0).status, kWrongKind);
    CHECK_EQ(r.read("Samples/a.wav", 0).status, kNotFound);
    CHECK_EQ(r.read("/Samples/../Samples/a.wav", 0).status, kNotFound);
    CHECK_EQ(r.read("/" + std::string(220, 'a'), 0).status, kNotFound);
    CardRig::Data d = r.read("/Samples/a.wav", 5000);
    CHECK(d.status == kBadOffset && d.total == 5000 && d.data.empty());
    CHECK_EQ(r.read("/Samples/a.wav", 4000000000u).status, kBadOffset);
    d = r.read("/Samples/a.wav", 4999);
    CHECK(d.status == kOk && d.data.size() == 1 && d.data[0] == data[4999]);
    // a read error: answered, and the next read opens the file again
    r.disk->failReads = true;
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kReadError);
    r.disk->failReads = false;
    r.disk->opens = 0;
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kOk);
    CHECK_EQ(r.disk->opens, 1);
    // no card
    r.disk->present = false;
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kNoCard);
    r.disk->present = true;
    d = r.read("/Samples/a.wav", 1024);
    CHECK(d.status == kOk && std::equal(d.data.begin(), d.data.end(), data.begin() + 1024));
}

TEST(card_queue_and_busy) {
    CardRig r;
    Bytes data = content(20000, 5);
    r.file("Samples/a.wav", data);
    r.file("Samples/b.wav", content(10, 6));
    // eleven reads at once: eight wait and are answered in order, three are dropped
    for (int i = 0; i < 11; ++i) r.h->send("CARD_READ", {I(900 + i), I(static_cast<uint32_t>(i) * 1024), S("/Samples/a.wav")});
    std::vector<CardRig::Data> got;
    for (const Frame& f : r.pump(6))
        if (f.id == static_cast<uint8_t>(Msg::CARD_DATA)) got.push_back(CardRig::parseData(f));
    CHECK_EQ(got.size(), static_cast<size_t>(kCardQueue));
    for (size_t i = 0; i < got.size(); ++i) {
        CHECK_EQ(got[i].req, 900 + i);
        CHECK_EQ(got[i].status, kOk);
        CHECK(std::equal(got[i].data.begin(), got[i].data.end(), data.begin() + static_cast<long>(i) * 1024));
    }
    // at most kCardPerPoll answers per pass
    for (int i = 0; i < 8; ++i) r.h->send("CARD_READ", {I(950 + i), I(0), S("/Samples/a.wav")});
    int first = 0;
    for (const Frame& f : r.pump(1))
        if (f.id == static_cast<uint8_t>(Msg::CARD_DATA)) ++first;
    CHECK_EQ(first, kCardPerPoll);
    CHECK_EQ(r.files->waiting(), 4);
    r.pump(2);
    CHECK_EQ(r.files->waiting(), 0);
    // another path while requests wait: BUSY at once, the waiting ones are answered
    r.h->send("CARD_READ", {I(1), I(0), S("/Samples/a.wav")});
    r.h->send("CARD_READ", {I(2), I(0), S("/Samples/b.wav")});
    r.h->send("CARD_DIR_REQ", {I(3), I(0), S("/Samples")});
    r.h->send("CARD_READ", {I(4), I(1024), S("/Samples/a.wav")});
    std::string order;
    for (const Frame& f : r.pump(3)) {
        if (f.id == static_cast<uint8_t>(Msg::CARD_DATA)) {
            auto d = CardRig::parseData(f);
            order += "data " + std::to_string(d.req) + ":" + std::to_string(d.status) + ";";
        }
        if (f.id == static_cast<uint8_t>(Msg::CARD_DIR)) {
            auto d = CardRig::parseDir(f);
            order += "dir " + std::to_string(d.req) + ":" + std::to_string(d.status) + ";";
        }
    }
    CHECK_STR(order, "data 2:6;dir 3:6;data 1:0;data 4:0;");
    // busy (a firmware transfer, or the project import at work): BUSY for both, at once and for waiting requests
    r.h->send("CARD_READ", {I(10), I(0), S("/Samples/a.wav")});
    r.h->poll();
    CHECK_EQ(r.files->waiting(), 1);
    r.files->setBusy(true);
    {
        auto f = r.pump();  // the waiting one is answered BUSY
        CHECK_EQ(Host::count(f, Msg::CARD_DATA), 1);
        auto d = CardRig::parseData(Host::only(f, Msg::CARD_DATA));
        CHECK(d.req == 10 && d.status == kBusy && d.data.empty());
    }
    CHECK_EQ(r.files->waiting(), 0);
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kBusy);
    CHECK_EQ(r.list("/Samples", 0).status, kBusy);
    r.files->setBusy(false);
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kOk);
    CHECK_EQ(r.list("/Samples", 0).status, kOk);
    // a new session forgets the open file and the queue
    r.h->send("CARD_READ", {I(20), I(0), S("/Samples/a.wav")});
    r.h->poll();
    r.h->hello(1, 7);
    r.h->take();
    CHECK_EQ(r.files->waiting(), 0);
    CHECK(!r.state.fileOpen);
    r.disk->opens = 0;
    CHECK_EQ(r.read("/Samples/a.wav", 0).status, kOk);
    CHECK_EQ(r.disk->opens, 1);
}
