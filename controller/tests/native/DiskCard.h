// ProjectCard on a folder of this computer: the folder is the card's root ("/Projects/x" -> <root>/Projects/x).
// Used by the native tests of the project import and by controller/tools/tpdump.cpp. Read only.
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "model/StcProjectReader.h"

namespace stctest {

class DiskCard : public stc::ProjectCard {
public:
    explicit DiskCard(std::string root) : root_(std::move(root)) {}
    ~DiskCard() override { close(); }

    bool present = true;
    int opens = 0, reads = 0, dirOpens = 0;  // counted for the tests
    bool failReads = false;
    bool showDotFiles = false;  // a card lists dot files that have no hidden attribute

    bool cardPresent() override { return present; }
    bool exists(const char* path) override {
        std::error_code ec;
        return present && std::filesystem::exists(root_ + path, ec);
    }
    bool open(const char* path, uint32_t& size) override {
        close();
        std::error_code ec;
        if (!present || !std::filesystem::is_regular_file(root_ + path, ec)) return false;
        file_ = std::fopen((root_ + path).c_str(), "rb");
        if (!file_) return false;
        ++opens;
        std::fseek(file_, 0, SEEK_END);
        size = static_cast<uint32_t>(std::ftell(file_));
        return true;
    }
    size_t read(uint32_t offset, uint8_t* buf, size_t len) override {
        if (!file_ || !present || failReads) return 0;
        ++reads;
        if (std::fseek(file_, static_cast<long>(offset), SEEK_SET) != 0) return 0;
        return std::fread(buf, 1, len, file_);
    }
    void close() override {
        if (file_) std::fclose(file_);
        file_ = nullptr;
    }
    bool dirOpen(const char* path) override {
        dir_.clear();
        dirPos_ = 0;
        std::error_code ec;
        if (!present || !std::filesystem::is_directory(root_ + path, ec)) return false;
        ++dirOpens;
        for (const auto& e : std::filesystem::directory_iterator(root_ + path, ec)) {
            std::string name = e.path().filename().string();
            if (name.empty()) continue;
            if (name[0] == '.' && !showDotFiles) continue;  // hidden on a card: AM_HID; here: dot files
            bool isDir = e.is_directory(ec);
            dir_.push_back({name, isDir, isDir ? 0u : static_cast<uint32_t>(e.file_size(ec))});
        }
        return true;
    }
    bool dirNext(char* name, size_t cap, bool& isDir, uint32_t& size) override {
        while (dirPos_ < dir_.size()) {
            const auto& e = dir_[dirPos_++];
            if (e.name.size() + 1 > cap) continue;
            std::snprintf(name, cap, "%s", e.name.c_str());
            isDir = e.dir;
            size = e.size;
            return true;
        }
        return false;
    }
    void dirClose() override { dir_.clear(); }

private:
    std::string root_;
    std::FILE* file_ = nullptr;
    struct Entry {
        std::string name;
        bool dir;
        uint32_t size;
    };
    std::vector<Entry> dir_;
    size_t dirPos_ = 0;
};

}  // namespace stctest
