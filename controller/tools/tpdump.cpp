// tpdump: runs the firmware's project reader (core/controller/model/StcProjectReader) on a project folder of
// this computer and prints what a host would get, to check the reader against real projects.
//
//   make -C controller/tests/native tpdump
//   build/stc-native/tpdump <project folder> [--all] [--out <folder>]
//
// <project folder> holds project.mt, patterns/ and instruments/ (a folder of the card's /Projects, or a copy).
// Prints INFO and the first instrument's INSTRUMENT, then reads every item once in slices of 1024 bytes and
// prints the sizes. --all prints every INSTRUMENT. --out writes every item to a folder (info.json,
// instrument_NN.json, pattern_NNN.bin, sample_NN.wav), to compare with what a device sent. The folder is only read: it is reached through a link in a
// temporary folder that stands for the card.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <unistd.h>

#include "../tests/native/DiskCard.h"
#include "model/StcProjectReader.h"

using namespace stc;

static bool readAll(ProjectReader& r, ImportKind kind, uint16_t index, std::string& out) {
    out.clear();
    uint32_t total = 0;
    for (uint32_t off = 0; off == 0 || off < total;) {
        uint8_t buf[kImportChunk];
        size_t len = 0;
        ImportReadStatus s = r.readItem(static_cast<uint8_t>(kind), index, off, buf, sizeof buf, len, total);
        if (s != ImportReadStatus::OK || len == 0) {
            std::fprintf(stderr, "read kind %d index %u offset %u: status %d\n", static_cast<int>(kind), index, off,
                         static_cast<int>(s));
            return false;
        }
        out.append(reinterpret_cast<char*>(buf), len);
        off += static_cast<uint32_t>(len);
    }
    return out.size() == total;
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc < 2) {
        std::fprintf(stderr, "usage: tpdump <project folder> [--all] [--out <folder>]\n");
        return 2;
    }
    bool all = false;
    std::string out;  // --out: every item is also written there (info.json, instrument_NN.json, pattern_NNN.bin, sample_NN.wav)
    for (int a = 2; a < argc; ++a) {
        if (std::string(argv[a]) == "--all") all = true;
        else if (std::string(argv[a]) == "--out" && a + 1 < argc) out = argv[++a];
    }
    auto save = [&](const char* format, int number, const std::string& bytes) {
        if (out.empty()) return;
        char file[64];
        std::snprintf(file, sizeof file, format, number);
        std::filesystem::create_directories(out);
        FILE* f = std::fopen((std::filesystem::path(out) / file).c_str(), "wb");
        if (f) { std::fwrite(bytes.data(), 1, bytes.size(), f); std::fclose(f); }
    };
    fs::path project = fs::absolute(argv[1]);
    if (project.filename().empty()) project = project.parent_path();
    if (!fs::exists(project / "project.mt")) {
        std::fprintf(stderr, "%s: no project.mt\n", project.c_str());
        return 2;
    }
    // a card with this one project
    fs::path card = fs::temp_directory_path() / ("tpdump-" + std::to_string(std::rand()) + std::to_string(::getpid()));
    fs::create_directories(card / "Projects");
    std::string name = "project";  // the folder's own name may be longer than the 32 characters a name may have
    fs::create_directory_symlink(project, card / "Projects" / name);

    int rc = 0;
    {
        stctest::DiskCard disk(card.string());
        static ProjectReaderState state;
        ProjectReader reader(disk, nullptr, state);
        reader.tpOpen(name.c_str());
        int passes = 0;
        while (reader.opening() && passes < 1000) {
            reader.poll();
            ++passes;
        }
        if (!reader.isOpen()) {
            std::fprintf(stderr, "the reader could not open the project (after %d passes)\n", passes);
            rc = 1;
        } else {
            std::string info, item;
            if (!readAll(reader, ImportKind::INFO, 0, info)) rc = 1;
            save("info.json", 0, info);
            std::printf("INFO (%zu bytes, opened in %d passes)\n%s\n\n", info.size(), passes, info.c_str());
            const ProjectReaderState& st = reader.state();
            bool first = true;
            size_t patternBytes = 0, sampleBytes = 0, instrumentBytes = 0;
            int patterns = 0, samples = 0, instruments = 0;
            for (int i = 0; i < tp::kInstrumentSlots; ++i) {
                bool listed = i < tp::kSampleInstruments ? st.slots[i].state != ProjectReaderState::SLOT_NONE
                                                         : ((st.instrumentUsed[i >> 3] >> (i & 7)) & 1) != 0;
                if (!listed) continue;
                if (!readAll(reader, ImportKind::INSTRUMENT, static_cast<uint16_t>(i), item)) rc = 1;
                ++instruments;
                save("instrument_%02d.json", i, item);
                instrumentBytes += item.size();
                if (first || all) std::printf("INSTRUMENT %d (%zu bytes)\n%s\n\n", i, item.size(), item.c_str());
                first = false;
            }
            for (int p = 1; p <= 255; ++p) {
                if (!st.patternRows[p]) continue;
                if (!readAll(reader, ImportKind::PATTERN, static_cast<uint16_t>(p), item)) rc = 1;
                ++patterns;
                save("pattern_%03d.bin", p, item);
                patternBytes += item.size();
                int notes = 0, fx = 0;
                for (size_t s = 4; s + 8 <= item.size(); s += 8) {
                    if (static_cast<uint8_t>(item[s]) < 128) ++notes;
                    if (item[s + 2]) ++fx;
                    if (item[s + 5]) ++fx;
                }
                std::printf("PATTERN %3d: %3d rows, %2d tracks, %4d notes, %4d effects\n", p, st.patternRows[p],
                            static_cast<uint8_t>(item[1]), notes, fx);
            }
            for (int i = 0; i < tp::kSampleInstruments; ++i) {
                if (st.slots[i].state != ProjectReaderState::SLOT_OK || st.slots[i].frames == 0) continue;
                if (!readAll(reader, ImportKind::SAMPLE, static_cast<uint16_t>(i), item)) rc = 1;
                ++samples;
                save("sample_%02d.wav", i, item);
                sampleBytes += item.size();
                std::printf("SAMPLE %2d: %-32s %8zu bytes, %u frames, %u channel(s)\n", i, st.slots[i].name,
                            item.size(), st.slots[i].frames, st.slots[i].channels);
            }
            std::printf("\n%d instruments (%zu bytes), %d patterns (%zu bytes), %d samples (%zu bytes); %d file opens, "
                        "%d reads\n",
                        instruments, instrumentBytes, patterns, patternBytes, samples, sampleBytes, disk.opens,
                        disk.reads);
        }
    }
    std::error_code ec;
    fs::remove(card / "Projects" / name, ec);
    fs::remove(card / "Projects", ec);
    fs::remove(card, ec);
    return rc;
}
