// StcModel: the pattern window (PATTERN_BEGIN / PATTERN_CELLS / PATTERN_END) and local edits.
#include <string.h>

#include "model/StcModel.h"

namespace stc {

namespace {

constexpr uint8_t kFieldBits = CellBits::NOTE | CellBits::INSTR | CellBits::FX1 | CellBits::FX2 | CellBits::VEL |
                               CellBits::MICRO | CellBits::EXTRA;

void setEmpty(Cell& c) {
    c.note = Note::NONE;
    c.fx1Type = c.fx2Type = 0;
    c.vel = c.micro = 0;
    c.bits = 0;
    c.instr = 0;
    c.fx1Value = c.fx2Value = 0;
}

size_t fieldBytes(uint8_t mask) {
    size_t n = 0;
    if (mask & CellBits::NOTE) n += 1;
    if (mask & CellBits::INSTR) n += 2;
    if (mask & CellBits::FX1) n += 3;
    if (mask & CellBits::FX2) n += 3;
    if (mask & CellBits::VEL) n += 1;
    if (mask & CellBits::MICRO) n += 1;
    return n;
}

inline int16_t rd16(const uint8_t* p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }

// Walks the cell data of a PATTERN_CELLS message. With apply == nullptr it only validates. Returns false if the
// data is malformed: a run of 0 or past the end, a cell cut short, or fewer cells than total.
struct CellTarget {
    StcModel* model;
    uint16_t trackStart;
    uint8_t trackCount;
    uint16_t rowStart;
};

bool walkCells(const uint8_t* p, size_t n, uint32_t total, const CellTarget* t, Cell* (*lookup)(StcModel*, uint16_t, uint16_t)) {
    if (total == 0) return true;
    if (total > static_cast<uint32_t>(n) * 127u) return false;  // cannot possibly describe that many cells
    size_t pos = 0;
    uint32_t c = 0;
    while (c < total) {
        if (pos >= n) return false;
        uint8_t b = p[pos++];
        uint32_t k = 1;
        Cell v;
        setEmpty(v);
        if (b & CellBits::RUN) {
            k = b & 0x7F;
            if (k == 0 || k > total - c) return false;
        } else {
            uint8_t mask = b & kFieldBits;
            size_t need = fieldBytes(mask);
            if (need > n - pos) return false;
            const uint8_t* f = p + pos;
            pos += need;
            if (t) {
                v.bits = mask;
                if (mask & CellBits::NOTE) v.note = *f++;
                if (mask & CellBits::INSTR) {
                    v.instr = static_cast<uint16_t>(rd16(f));
                    f += 2;
                }
                if (mask & CellBits::FX1) {
                    v.fx1Type = f[0];
                    v.fx1Value = rd16(f + 1);
                    f += 3;
                }
                if (mask & CellBits::FX2) {
                    v.fx2Type = f[0];
                    v.fx2Value = rd16(f + 1);
                    f += 3;
                }
                if (mask & CellBits::VEL) v.vel = *f++;
                if (mask & CellBits::MICRO) v.micro = *f++;
            }
        }
        if (t) {
            for (uint32_t i = 0; i < k; ++i) {
                uint32_t idx = c + i;
                uint32_t row = t->rowStart + idx / t->trackCount;
                uint32_t trk = t->trackStart + idx % t->trackCount;
                if (row <= 0xFFFF && trk <= 0xFFFF) {
                    Cell* dst = lookup(t->model, static_cast<uint16_t>(trk), static_cast<uint16_t>(row));
                    if (dst) *dst = v;
                }
            }
        }
        c += k;
    }
    return true;
}

}  // namespace

void StcModel::clearWindowCells() {
    for (uint16_t t = 0; t < kWindowTracks; ++t)
        for (uint16_t r = 0; r < kWindowRows; ++r) setEmpty(window.cells[t][r]);
}

bool StcModel::inWindow(uint16_t absTrack, uint16_t row) const {
    if (!window.valid) return false;
    if (absTrack < window.trackStart || absTrack - window.trackStart >= window.trackCount) return false;
    return row < window.length && row < kWindowRows;
}

const Cell* StcModel::cell(uint16_t absTrack, uint16_t row) const {
    return inWindow(absTrack, row) ? &window.cells[absTrack - window.trackStart][row] : nullptr;
}

Cell* StcModel::cellMut(uint16_t absTrack, uint16_t row) {
    return inWindow(absTrack, row) ? &window.cells[absTrack - window.trackStart][row] : nullptr;
}

bool StcModel::viewPattern(uint16_t patternId, uint16_t trackStart, uint8_t trackCount) {
    if (trackCount > kWindowTracks) trackCount = static_cast<uint8_t>(kWindowTracks);
    requestedPatternId_ = patternId;
    requestedTrackStart_ = trackStart;
    requestedTrackCount_ = trackCount;
    return out.sendViewPattern(patternId, trackStart, trackCount);
}

void StcModel::onPatternBegin(Reader& r) {
    uint16_t pid = r.u16();
    uint16_t rev = r.u16();
    uint16_t length = r.u16();
    uint16_t trackStart = r.u16();
    uint8_t trackCount = r.u8();
    char name[kPatternNameLen + 1];
    r.str(name, sizeof name);
    if (!r.ok()) return;
    if (trackCount > kWindowTracks) trackCount = static_cast<uint8_t>(kWindowTracks);  // the device shows 16 at most
    window.valid = true;
    window.complete = false;
    window.patternId = pid;
    window.rev = rev;
    window.length = length > kWindowRows ? kWindowRows : length;
    window.trackStart = trackStart;
    window.trackCount = trackCount;
    memcpy(window.name, name, sizeof name);
    clearWindowCells();
    dirty_ |= Dirty::PATTERN_WINDOW;
    markRowsDirty(0, kWindowRows - 1);
}

void StcModel::onPatternCells(Reader& r) {
    uint16_t pid = r.u16();
    uint16_t rev = r.u16();
    uint16_t trackStart = r.u16();
    uint8_t trackCount = r.u8();
    uint16_t rowStart = r.u16();
    uint16_t rowCount = r.u16();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    if (!window.valid || pid != window.patternId || rev != window.rev) {
        ++counters.staleCells;
        return;
    }
    uint32_t total = static_cast<uint32_t>(rowCount) * trackCount;
    if (!walkCells(d, n, total, nullptr, nullptr)) {
        r.fail();
        return;
    }
    if (total == 0) return;
    CellTarget t{this, trackStart, trackCount, rowStart};
    walkCells(d, n, total, &t, [](StcModel* m, uint16_t trk, uint16_t row) { return m->cellMut(trk, row); });
    uint32_t last = static_cast<uint32_t>(rowStart) + rowCount - 1;
    markRowsDirty(rowStart, static_cast<uint16_t>(last > 0xFFFF ? 0xFFFF : last));
}

void StcModel::onPatternEnd(Reader& r) {
    uint16_t pid = r.u16();
    uint16_t rev = r.u16();
    if (!r.ok()) return;
    if (!window.valid || pid != window.patternId || rev != window.rev) {
        ++counters.staleCells;
        return;
    }
    window.complete = true;
    dirty_ |= Dirty::PATTERN_WINDOW;
}

// ---------------------------------------------------------------- overview (protocol 1.6)

bool StcModel::viewOverview(uint16_t patternId, uint16_t trackStart, uint8_t trackCount) {
    if (!overviewSupported()) return false;
    if (trackCount > kOverviewTracks) trackCount = static_cast<uint8_t>(kOverviewTracks);
    overviewPatternId_ = patternId;
    overviewTrackStart_ = trackStart;
    overviewTrackCount_ = trackCount;
    return out.sendViewOverview(patternId, trackStart, trackCount);
}

void StcModel::onPatternNotes(Reader& r) {
    uint16_t pid = r.u16();
    uint16_t length = r.u16();
    uint16_t trackStart = r.u16();
    uint8_t trackCount = r.u8();
    uint16_t rowStart = r.u16();
    uint16_t rowCount = r.u16();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    if (trackCount == 0 || trackCount > kOverviewTracks || length > kWindowRows ||
        static_cast<uint32_t>(rowStart) + rowCount > kWindowRows || n != static_cast<size_t>(trackCount) * rowCount) {
        r.fail();
        return;
    }
    if (overviewTrackCount_ == 0 || trackStart != overviewTrackStart_ || trackCount != overviewTrackCount_ ||
        (overviewPatternId_ != 0xFFFF && pid != overviewPatternId_)) {
        ++counters.staleNotes;
        return;
    }
    if (!overview.valid || overview.patternId != pid || overview.length != length ||
        overview.trackStart != trackStart || overview.trackCount != trackCount) {
        memset(&overview, 0, sizeof overview);
        overview.valid = true;
        overview.patternId = pid;
        overview.length = length;
        overview.trackStart = trackStart;
        overview.trackCount = trackCount;
    }
    for (uint16_t i = 0; i < rowCount; ++i) {
        uint16_t row = static_cast<uint16_t>(rowStart + i);
        memset(overview.data[row], static_cast<uint8_t>(OverviewNote::NONE), sizeof overview.data[row]);
        memcpy(overview.data[row], d + static_cast<size_t>(i) * trackCount, trackCount);
        overview.rowKnown[row >> 3] = static_cast<uint8_t>(overview.rowKnown[row >> 3] | (1u << (row & 7)));
    }
    dirty_ |= Dirty::OVERVIEW;
}

uint8_t StcModel::overviewNoteOf(const Cell& c) {
    if (c.has(CellBits::NOTE)) {
        if (c.note <= Note::MAX) {
            const uint8_t extra = static_cast<uint8_t>(OverviewNote::EXTRA);
            const bool mark = c.has(CellBits::EXTRA) && c.note + extra <= static_cast<uint8_t>(OverviewNote::EXTRA_MAX);
            return static_cast<uint8_t>(mark ? c.note + extra : c.note);
        }
        if (c.note == Note::OFF) return static_cast<uint8_t>(OverviewNote::OFF);
        if (c.note == Note::CUT) return static_cast<uint8_t>(OverviewNote::CUT);
    }
    const uint8_t other = CellBits::INSTR | CellBits::FX1 | CellBits::FX2 | CellBits::VEL | CellBits::MICRO | CellBits::EXTRA;
    return static_cast<uint8_t>((c.bits & other) ? OverviewNote::OTHER : OverviewNote::NONE);
}

int StcModel::overviewNoteAt(uint16_t absTrack, uint16_t row) const {
    // the window's cell where it is loaded and shows the same pattern: it has the local edits already
    if (window.complete && (!overview.valid || window.patternId == overview.patternId)) {
        const Cell* c = cell(absTrack, row);
        if (c) return overviewNoteOf(*c);
    }
    if (!overview.valid || row >= overview.length || row >= kWindowRows) return kOverviewUnknown;
    if (absTrack < overview.trackStart || absTrack - overview.trackStart >= overview.trackCount) return kOverviewUnknown;
    if (!(overview.rowKnown[row >> 3] & (1u << (row & 7)))) return kOverviewUnknown;
    return overview.data[row][absTrack - overview.trackStart];
}

// ---------------------------------------------------------------- local edits

bool StcModel::applyLocal(const CellWrite& w) {
    Cell* c = cellMut(w.track, w.row);
    if (!c) return false;
    uint8_t clr = w.clearMask & kFieldBits;
    if (clr & CellBits::NOTE) c->note = Note::NONE;
    if (clr & CellBits::INSTR) c->instr = 0;
    if (clr & CellBits::FX1) c->fx1Type = 0, c->fx1Value = 0;
    if (clr & CellBits::FX2) c->fx2Type = 0, c->fx2Value = 0;
    if (clr & CellBits::VEL) c->vel = 0;
    if (clr & CellBits::MICRO) c->micro = 0;
    c->bits = static_cast<uint8_t>(c->bits & ~clr);
    uint8_t set = w.setMask & kFieldBits;
    if (set & CellBits::NOTE) c->note = w.note;
    if (set & CellBits::INSTR) c->instr = w.instr;
    if (set & CellBits::FX1) c->fx1Type = w.fx1Type, c->fx1Value = w.fx1Value;
    if (set & CellBits::FX2) c->fx2Type = w.fx2Type, c->fx2Value = w.fx2Value;
    if (set & CellBits::VEL) c->vel = w.vel;
    if (set & CellBits::MICRO) c->micro = w.micro;
    c->bits |= set;
    markRowsDirty(w.row, w.row);
    return true;
}

CellWrite StcModel::cellWriteFrom(uint16_t track, uint16_t row, const Cell& c, uint8_t setBits, uint8_t clearBits) {
    CellWrite w;
    w.track = track;
    w.row = row;
    w.setMask = setBits;
    w.clearMask = clearBits;
    w.note = c.note;
    w.instr = c.instr;
    w.fx1Type = c.fx1Type;
    w.fx1Value = c.fx1Value;
    w.fx2Type = c.fx2Type;
    w.fx2Value = c.fx2Value;
    w.vel = c.vel;
    w.micro = c.micro;
    return w;
}

static CellWrite emptyWrite(uint16_t track, uint16_t row) {
    CellWrite w;
    memset(&w, 0, sizeof w);
    w.track = track;
    w.row = row;
    w.note = Note::NONE;
    return w;
}

bool StcModel::setNote(uint16_t track, uint16_t row, uint8_t note) {
    CellWrite w = emptyWrite(track, row);
    w.setMask = CellBits::NOTE;
    w.note = note;
    return applyLocal(w);
}

bool StcModel::setInstrument(uint16_t track, uint16_t row, uint16_t instr) {
    CellWrite w = emptyWrite(track, row);
    w.setMask = CellBits::INSTR;
    w.instr = instr;
    return applyLocal(w);
}

bool StcModel::setFx(uint16_t track, uint16_t row, uint8_t column, uint8_t type, int16_t value) {
    CellWrite w = emptyWrite(track, row);
    if (column == 0) {
        w.setMask = CellBits::FX1;
        w.fx1Type = type;
        w.fx1Value = value;
    } else {
        w.setMask = CellBits::FX2;
        w.fx2Type = type;
        w.fx2Value = value;
    }
    return applyLocal(w);
}

bool StcModel::setVelocity(uint16_t track, uint16_t row, uint8_t vel) {
    CellWrite w = emptyWrite(track, row);
    w.setMask = CellBits::VEL;
    w.vel = vel;
    return applyLocal(w);
}

bool StcModel::setMicro(uint16_t track, uint16_t row, uint8_t micro) {
    CellWrite w = emptyWrite(track, row);
    w.setMask = CellBits::MICRO;
    w.micro = micro;
    return applyLocal(w);
}

bool StcModel::clearFields(uint16_t track, uint16_t row, uint8_t cellBits) {
    CellWrite w = emptyWrite(track, row);
    w.clearMask = cellBits;
    return applyLocal(w);
}

bool StcModel::writeSteps(const CellWrite* writes, size_t count, uint8_t gesture) {
    if (!window.valid || (!writes && count)) return false;
    for (size_t i = 0; i < count; ++i) applyLocal(writes[i]);
    return out.sendStepWrite(window.patternId, gesture, writes, count);
}

}  // namespace stc
