// StcModel: screens and pages (PAGE, SLOT_*, LIST_*, WAVE_*, PAGE_TEXT, TITLE).
#include <string.h>

#include "model/StcModel.h"

namespace stc {

namespace {
constexpr uint32_t kRequestRetryMs = 500;
constexpr uint64_t kWindowMask = (kListWindowItems >= 64) ? ~0ull : ((1ull << kListWindowItems) - 1);
}  // namespace

// ---------------------------------------------------------------- screens

bool StcModel::enterScreen(Screen s, uint8_t flags) {
    uint8_t sc = static_cast<uint8_t>(s);
    if (sc >= kScreenCount) return false;
    if (sc != screen_ || page.screen != sc) {
        screen_ = sc;
        resetPage(sc);
    }
    // Standby and Device are local screens the host never sees.
    if (s == Screen::STANDBY || s == Screen::DEVICE) return true;
    return out.sendScreen(s, flags);
}

uint16_t StcModel::lastPageId(Screen s) const {
    uint8_t sc = static_cast<uint8_t>(s);
    if (sc >= kScreenCount || !(lastPageKnown_ & (1u << sc))) return 0xFFFF;
    return lastPageId_[sc];
}

void StcModel::resetList(ListState& l) { memset(&l, 0, sizeof l); }

void StcModel::resetPage(uint8_t screen) {
    memset(&page, 0, sizeof page);
    page.screen = screen;
    page.focus = 0xFF;
    page.focusList = 0xFF;
    dirty_ |= Dirty::PAGE | Dirty::SLOTS | Dirty::OPTIONS | Dirty::LISTS | Dirty::WAVE | Dirty::MARKERS |
              Dirty::PAGE_TEXT | Dirty::TITLE | Dirty::SLOT_METERS;
    dirtySlots_ = 0xFF;
    dirtyLists_ = 0x0F;
}

bool StcModel::pageMessageFor(uint16_t pageId) {
    if (page.valid && page.pageId == pageId) return true;
    ++counters.otherPage;
    return false;
}

bool StcModel::slotFocusable(uint8_t slot) const {
    if (slot >= kSlots || !page.valid) return false;
    const SlotState& s = page.slots[slot];
    if (s.flags & (SlotFlags::INACTIVE | SlotFlags::NO_FOCUS | SlotFlags::CONTINUED)) return false;
    switch (static_cast<SlotKind>(s.kind)) {
    case SlotKind::BAR:
    case SlotKind::OPTIONS:
    case SlotKind::VALUE:
    case SlotKind::METER_BAR:
    case SlotKind::LIST: return true;
    default: return false;
    }
}

uint8_t StcModel::defaultFocus() const {
    for (uint8_t i = 0; i < kSlots; ++i)
        if (slotFocusable(i)) return i;
    return 0xFF;
}

bool StcModel::listOverSlots(uint8_t list) const {
    return list < kMaxLists && page.lists[list].valid && (page.lists[list].flags & ListFlags::OVER_SLOTS);
}

uint8_t StcModel::listOfSlot(uint8_t slot) const {
    if (slot >= kSlots || page.slots[slot].kind != static_cast<uint8_t>(SlotKind::LIST)) return 0xFF;
    for (uint8_t l = 0; l < kMaxLists; ++l)
        if (page.lists[l].valid && !(page.lists[l].flags & ListFlags::OVER_SLOTS) && page.lists[l].slotStart == slot)
            return l;
    return 0xFF;
}

uint8_t StcModel::focusedList() const {
    if (page.focusList < kMaxLists) return listOverSlots(page.focusList) ? page.focusList : 0xFF;
    return listOfSlot(page.focus);
}

void StcModel::setFocus(uint8_t slot) {
    if (!slotFocusable(slot)) return;
    if (slot == page.focus && page.focusList == 0xFF) {
        page.focusTouched = true;
        return;
    }
    if (page.focus < kSlots) dirtySlots_ |= static_cast<uint8_t>(1u << page.focus);
    dirtySlots_ |= static_cast<uint8_t>(1u << slot);
    page.focus = slot;
    page.focusList = 0xFF;
    page.focusTouched = true;
    dirty_ |= Dirty::SLOTS;
}

bool StcModel::setFocusList(uint8_t list) {
    if (!listOverSlots(list)) return false;
    if (page.focus < kSlots) {
        dirtySlots_ |= static_cast<uint8_t>(1u << page.focus);
        dirty_ |= Dirty::SLOTS;
    }
    page.focus = 0xFF;
    page.focusList = list;
    page.focusTouched = true;
    return true;
}

bool StcModel::moveFocus(int dir) {
    if (!page.valid || dir == 0) return false;
    // the focus order: per column, the OVER_SLOTS lists starting there (list order), then the slot
    uint8_t order[kSlots + kMaxLists];  // < 0x80: slot, >= 0x80: list | 0x80
    uint8_t n = 0;
    int at = -1;
    for (uint8_t c = 0; c < kSlots; ++c) {
        for (uint8_t l = 0; l < kMaxLists; ++l) {
            if (listOverSlots(l) && page.lists[l].slotStart == c) {
                if (page.focusList == l) at = n;
                order[n++] = static_cast<uint8_t>(0x80 | l);
            }
        }
        if (slotFocusable(c)) {
            if (page.focusList == 0xFF && page.focus == c) at = n;
            order[n++] = c;
        }
    }
    // OVER_SLOTS lists that start past the last column still count (at the end)
    for (uint8_t l = 0; l < kMaxLists; ++l) {
        if (listOverSlots(l) && page.lists[l].slotStart >= kSlots) {
            if (page.focusList == l) at = n;
            order[n++] = static_cast<uint8_t>(0x80 | l);
        }
    }
    if (n == 0) return false;
    int next;
    if (at < 0) {
        next = dir > 0 ? 0 : n - 1;
    } else {
        next = at + (dir > 0 ? 1 : -1);
        if (next < 0 || next >= n) return false;
    }
    if (order[next] & 0x80) return setFocusList(static_cast<uint8_t>(order[next] & 0x7F));
    setFocus(order[next]);
    return true;
}

void StcModel::fixFocus() {
    if (page.focusList != 0xFF) {
        if (listOverSlots(page.focusList)) return;
        page.focusList = 0xFF;
    }
    if (slotFocusable(page.focus)) return;
    page.focus = defaultFocus();
    if (page.focus == 0xFF) {
        // nothing focusable among the slots: the first OVER_SLOTS list, if any
        for (uint8_t l = 0; l < kMaxLists; ++l) {
            if (listOverSlots(l)) {
                page.focusList = l;
                break;
            }
        }
    }
}

uint8_t StcModel::slotMeterLevel(uint8_t slot) const {
    if (slot >= kSlots || !page.metersValid) return 0;
    uint16_t src = page.meterSources[slot];
    if (src == static_cast<uint16_t>(MeterSource::NONE)) return 0;
    if (src == static_cast<uint16_t>(MeterSource::MASTER_LEFT)) return meters.masterL;
    if (src == static_cast<uint16_t>(MeterSource::MASTER_RIGHT)) return meters.masterR;
    return meterPeak(src);
}

const char* StcModel::slotOption(uint8_t slot, uint8_t i) const {
    if (slot >= kSlots) return nullptr;
    const SlotState& s = page.slots[slot];
    if (i >= s.optCount || s.optFirst + i >= page.optionCount) return nullptr;
    return page.options[s.optFirst + i];
}

static bool readSlot(Reader& r, SlotState& s) {
    s.kind = r.u8();
    s.flags = r.u8();
    s.span = r.u8();
    s.norm = r.u16();
    r.str(s.top, sizeof s.top);
    r.str(s.bottom, sizeof s.bottom);
    return r.ok();
}

void StcModel::onPage(Reader& r) {
    uint8_t screen = r.u8();
    uint16_t pageId = r.u16();
    uint8_t layout = r.u8();
    uint8_t flags = r.u8();
    uint8_t pageIndex = r.u8();
    uint8_t pageCount = r.u8();
    uint8_t focusSlot = r.u8();
    char title[kTitleLen + 1], rightTitle[kTitleLen + 1];
    r.str(title, sizeof title);
    r.str(rightTitle, sizeof rightTitle);
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (screen >= kScreenCount) return;  // a screen this firmware does not know
    lastPageId_[screen] = pageId;
    lastPageKnown_ = static_cast<uint16_t>(lastPageKnown_ | (1u << screen));
    if (screen != screen_) {
        ++counters.otherPage;  // the user has left that screen already
        return;
    }
    bool same = page.valid && page.pageId == pageId;
    if (!same) {
        resetPage(screen);
        page.pageId = pageId;
    }
    page.layout = layout;
    page.flags = flags;
    page.pageIndex = pageIndex;
    page.pageCount = pageCount;
    memcpy(page.title, title, sizeof title);
    memcpy(page.rightTitle, rightTitle, sizeof rightTitle);
    for (uint8_t i = 0; i < kSlots; ++i) {
        SlotState& s = page.slots[i];
        memset(&s, 0, sizeof s);  // PAGE replaces every slot and drops its options (section 9)
        if (i < n) {
            SlotState tmp;
            memset(&tmp, 0, sizeof tmp);
            if (!readSlot(r, tmp)) {
                n = i;  // malformed from here on: the rest of the slots stay empty
            } else {
                s = tmp;
            }
        }
    }
    // Slots beyond kSlots: read and dropped (r stays consistent; trailing data is ignored anyway).
    // PAGE resets the attachments (PROTOCOL.md section 9): options, page text, meter mapping. The host sends
    // them again right after. Lists, wave and markers belong to the pageId (reset above for a new one).
    page.optionCount = 0;
    page.optionsTruncated = false;
    page.text[0] = 0;
    page.text2[0] = 0;
    page.metersValid = false;
    for (uint8_t i = 0; i < kSlots; ++i) page.meterSources[i] = static_cast<uint16_t>(MeterSource::NONE);
    page.valid = true;
    if (!same) {
        page.focusList = 0xFF;
        page.focus = (focusSlot < kSlots && slotFocusable(focusSlot)) ? focusSlot : defaultFocus();
        // an explicit focusSlot counts as a placed focus: a later LIST_INFO ACTIVE does not override it
        page.focusTouched = focusSlot < kSlots && page.focus == focusSlot;
    }
    fixFocus();
    dirty_ |= Dirty::PAGE | Dirty::SLOTS | Dirty::TITLE | Dirty::OPTIONS | Dirty::PAGE_TEXT | Dirty::SLOT_METERS;
    dirtySlots_ = 0xFF;
}

void StcModel::onSlotUpdate(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t slot = r.u8();
    uint8_t flags = r.u8();
    uint16_t norm = r.u16();
    char top[kSlotTextLen + 1], bottom[kSlotTextLen + 1];
    r.str(top, sizeof top);
    r.str(bottom, sizeof bottom);
    if (!r.ok()) return;
    if (!pageMessageFor(pageId) || slot >= kSlots) return;
    SlotState& s = page.slots[slot];
    s.flags = flags;
    s.norm = norm;
    memcpy(s.top, top, sizeof top);
    memcpy(s.bottom, bottom, sizeof bottom);
    fixFocus();
    dirtySlots_ |= static_cast<uint8_t>(1u << slot);
    dirty_ |= Dirty::SLOTS;
}

void StcModel::removeSlotOptions(uint8_t slot) {
    SlotState& s = page.slots[slot];
    if (s.optCount == 0) return;
    uint8_t first = s.optFirst;
    uint8_t cnt = s.optCount;
    if (first + cnt > page.optionCount) cnt = static_cast<uint8_t>(page.optionCount - first);
    uint8_t tail = static_cast<uint8_t>(page.optionCount - first - cnt);
    if (tail) memmove(page.options[first], page.options[first + cnt], static_cast<size_t>(tail) * sizeof page.options[0]);
    page.optionCount = static_cast<uint8_t>(page.optionCount - cnt);
    for (uint8_t i = 0; i < kSlots; ++i)
        if (i != slot && page.slots[i].optCount && page.slots[i].optFirst > first)
            page.slots[i].optFirst = static_cast<uint8_t>(page.slots[i].optFirst - cnt);
    s.optFirst = 0;
    s.optCount = 0;
}

void StcModel::onSlotOptions(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t slot = r.u8();
    uint8_t selected = r.u8();
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (!pageMessageFor(pageId) || slot >= kSlots) return;
    removeSlotOptions(slot);
    SlotState& s = page.slots[slot];
    uint8_t first = page.optionCount;
    for (uint8_t i = 0; i < n; ++i) {
        char opt[kOptionLen + 1];
        r.str(opt, sizeof opt);
        if (!r.ok()) break;
        if (page.optionCount < kMaxOptions && page.optionCount - first < kMaxSlotOptions) {
            memcpy(page.options[page.optionCount], opt, sizeof opt);
            ++page.optionCount;
        } else {
            page.optionsTruncated = true;
        }
    }
    s.optFirst = first;
    s.optCount = static_cast<uint8_t>(page.optionCount - first);
    s.optSelected = selected;
    dirtySlots_ |= static_cast<uint8_t>(1u << slot);
    dirty_ |= Dirty::OPTIONS | Dirty::SLOTS;
}

// ---------------------------------------------------------------- lists

void StcModel::onListInfo(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t list = r.u8();
    uint8_t slotStart = r.u8();
    uint8_t slotSpan = r.u8();
    uint8_t flags = r.u8();
    uint32_t total = r.u32();
    uint32_t selected = r.u32();
    char title[kListTitleLen + 1];
    r.str(title, sizeof title);
    if (!r.ok()) return;
    if (!pageMessageFor(pageId) || list >= kMaxLists) return;
    ListState& l = page.lists[list];
    bool first = !l.valid;
    // Another title is another content (the Sample Loader entered or left a folder): the host's selection is new
    // (not an echo of an older one, so the local-move guard does not apply) and the items kept are someone else's
    // (asked for again: the host takes LIST_WINDOW as the device's window and sends it whole).
    bool otherContent = !first && strncmp(l.title, title, sizeof title) != 0;
    if (otherContent) {
        l.loaded = 0;
        l.requested = false;
        l.localMoved = false;
    }
    l.valid = true;  // items pushed before the first LIST_INFO are kept
    if (total < static_cast<uint64_t>(l.winStart) + kListWindowItems) {
        for (uint8_t i = 0; i < kListWindowItems; ++i)
            if (static_cast<uint64_t>(l.winStart) + i >= total) l.loaded &= ~(1ull << i);
    }
    l.slotStart = slotStart;
    l.slotSpan = slotSpan;
    l.flags = flags;
    l.total = total;
    bool guarded = l.localMoved && static_cast<uint32_t>(now_ - l.localMoveMs) < kLocalMoveGuardMs;
    if (!guarded) l.selected = selected;
    memcpy(l.title, title, sizeof title);
    // ListFlags::ACTIVE = "this list has the focus": taken on the list's first LIST_INFO of a pageId, unless the
    // user (or an explicit focusSlot) placed the focus already. The device owns the focus after that.
    if (first && (flags & ListFlags::ACTIVE) && !page.focusTouched) {
        if (flags & ListFlags::OVER_SLOTS) {
            page.focusList = list;
            page.focus = 0xFF;
        } else if (slotFocusable(slotStart)) {
            page.focusList = 0xFF;
            page.focus = slotStart;
        }
        dirtySlots_ = 0xFF;
        dirty_ |= Dirty::SLOTS;
    }
    fixFocus();
    dirtyLists_ |= static_cast<uint8_t>(1u << list);
    dirty_ |= Dirty::LISTS;
}

void StcModel::onListItems(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t list = r.u8();
    uint32_t start = r.u32();
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (!pageMessageFor(pageId) || list >= kMaxLists) return;
    ListState& l = page.lists[list];
    for (uint8_t i = 0; i < n; ++i) {
        ListItemState it;
        it.flags = r.u8();
        r.str(it.text, sizeof it.text);
        r.str(it.right, sizeof it.right);
        if (!r.ok()) break;
        uint64_t idx = static_cast<uint64_t>(start) + i;
        if (idx < l.winStart || idx - l.winStart >= kListWindowItems) continue;
        uint32_t k = static_cast<uint32_t>(idx - l.winStart);
        l.items[k] = it;
        l.loaded |= 1ull << k;
    }
    if (l.requested) {
        // the outstanding request is answered once its range is loaded
        bool all = true;
        for (uint32_t i = 0; i < l.reqCount; ++i) {
            uint64_t idx = static_cast<uint64_t>(l.reqStart) + i;
            if (idx < l.winStart || idx - l.winStart >= kListWindowItems) continue;
            if (!(l.loaded & (1ull << (idx - l.winStart)))) all = false;
        }
        if (all) l.requested = false;
    }
    dirtyLists_ |= static_cast<uint8_t>(1u << list);
    dirty_ |= Dirty::LISTS;
}

const ListItemState* StcModel::listItem(uint8_t list, uint32_t index) const {
    if (list >= kMaxLists) return nullptr;
    const ListState& l = page.lists[list];
    if (index < l.winStart || index - l.winStart >= kListWindowItems) return nullptr;
    if (l.valid && index >= l.total) return nullptr;
    uint32_t k = index - l.winStart;
    return (l.loaded & (1ull << k)) ? &l.items[k] : nullptr;
}

bool StcModel::listEnsure(uint8_t list, uint32_t first, uint8_t count) {
    if (list >= kMaxLists || !page.valid) return false;
    ListState& l = page.lists[list];
    if (count == 0) count = 1;
    if (count > kListWindowItems) count = static_cast<uint8_t>(kListWindowItems);
    if (l.valid) {
        if (l.total == 0) return true;
        if (first >= l.total) first = l.total - 1;
        if (static_cast<uint64_t>(first) + count > l.total) count = static_cast<uint8_t>(l.total - first);
    }
    // Move the window if the range is not inside it: centre the range, clamp to the list.
    bool inside = first >= l.winStart && static_cast<uint64_t>(first) + count <= static_cast<uint64_t>(l.winStart) + kListWindowItems;
    if (!inside) {
        uint32_t margin = (kListWindowItems - count) / 2;
        uint32_t ns = first > margin ? first - margin : 0;
        if (l.valid && l.total > kListWindowItems && ns > l.total - kListWindowItems) ns = l.total - kListWindowItems;
        uint32_t os = l.winStart;
        if (ns > os) {
            uint32_t d = ns - os;
            if (d >= kListWindowItems) {
                l.loaded = 0;
            } else {
                memmove(&l.items[0], &l.items[d], (kListWindowItems - d) * sizeof l.items[0]);
                l.loaded >>= d;
            }
        } else if (ns < os) {
            uint32_t d = os - ns;
            if (d >= kListWindowItems) {
                l.loaded = 0;
            } else {
                memmove(&l.items[d], &l.items[0], (kListWindowItems - d) * sizeof l.items[0]);
                l.loaded = (l.loaded << d) & kWindowMask;
            }
        }
        l.winStart = ns;
        l.requested = false;
        dirtyLists_ |= static_cast<uint8_t>(1u << list);
        dirty_ |= Dirty::LISTS;
    }
    // Missing items of the window (limited to the list's length when known).
    uint32_t span = kListWindowItems;
    if (l.valid) {
        uint32_t left = l.total > l.winStart ? l.total - l.winStart : 0;
        if (left < span) span = left;
    }
    bool missing = false;
    for (uint32_t i = 0; i < span && !missing; ++i)
        if (!(l.loaded & (1ull << i))) missing = true;
    if (!missing) return true;
    // Ask for the whole window, not only its missing part: the host takes LIST_WINDOW as "the window the device
    // keeps" and pushes later changes (a PLAYING item, a "Loading..." row that got its file, a renamed entry) only
    // inside the window asked for last (docs/polyend/PAGES.md, Lists).
    uint32_t rs = l.winStart;
    uint8_t rc = static_cast<uint8_t>(span);
    if (l.requested && l.reqStart == rs && l.reqCount == rc && static_cast<uint32_t>(now_ - l.reqMs) < kRequestRetryMs)
        return true;  // already asked
    if (!out.sendListWindow(page.pageId, list, rs, rc)) return false;
    l.requested = true;
    l.reqStart = rs;
    l.reqCount = rc;
    l.reqMs = now_;
    return true;
}

void StcModel::listSelectLocal(uint8_t list, uint32_t index, uint8_t mods) {
    if (list >= kMaxLists || !page.valid) return;
    ListState& l = page.lists[list];
    l.selected = index;
    l.localMoved = true;
    l.localMoveMs = now_;
    dirtyLists_ |= static_cast<uint8_t>(1u << list);
    dirty_ |= Dirty::LISTS;
    out.listSelectChanged(page.pageId, list, index, mods);
}

// ---------------------------------------------------------------- wave, markers, text

void StcModel::onWaveData(Reader& r) {
    uint16_t pageId = r.u16();
    uint32_t start = r.u32();
    uint32_t end = r.u32();
    uint16_t points = r.u16();
    uint16_t offset = r.u16();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    if (!pageMessageFor(pageId)) return;
    WaveState& w = page.wave;
    if (!w.hasView || w.start != start || w.end != end || w.points != points) {
        memset(&w, 0, sizeof w);
        w.hasView = true;
        w.start = start;
        w.end = end;
        w.points = points;
    }
    uint16_t keep = points < kWavePoints ? points : kWavePoints;
    size_t pairs = n / 2;
    for (size_t i = 0; i < pairs; ++i) {
        uint32_t idx = static_cast<uint32_t>(offset) + static_cast<uint32_t>(i);
        if (idx >= keep) break;
        w.minv[idx] = static_cast<int8_t>(d[2 * i]);
        w.maxv[idx] = static_cast<int8_t>(d[2 * i + 1]);
        uint8_t bit = static_cast<uint8_t>(1u << (idx & 7));
        if (!(w.got[idx >> 3] & bit)) {
            w.got[idx >> 3] |= bit;
            ++w.received;
        }
    }
    w.valid = keep > 0 && w.received >= keep;
    // A partial view counts as an answer in progress: ask again only if the rest does not come within 500 ms.
    w.requested = !w.valid;
    w.reqMs = now_;
    dirty_ |= Dirty::WAVE;
}

bool StcModel::requestWaveIfNeeded() {
    if (!page.valid || !(page.flags & PageFlags::HAS_WAVE) || page.wave.valid) return false;
    WaveState& w = page.wave;
    if (w.requested && static_cast<uint32_t>(now_ - w.reqMs) < kRequestRetryMs) return false;
    if (!out.sendWaveReq(page.pageId, 0, 0, kWavePoints)) return false;
    w.requested = true;
    w.reqMs = now_;
    return true;
}

void StcModel::onWaveMarkers(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (!pageMessageFor(pageId)) return;
    uint8_t c = 0;
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t kind = r.u8();
        uint32_t pos = r.u32();
        if (!r.ok()) break;
        if (c < kMaxMarkers) {
            page.markers[c].kind = kind;
            page.markers[c].pos = pos;
            ++c;
        }
    }
    page.markerCount = c;
    dirty_ |= Dirty::MARKERS;
}

void StcModel::onPageText(Reader& r) {
    uint16_t pageId = r.u16();
    char t1[kPageTextLen + 1], t2[kPageTextLen + 1];
    r.strMultiline(t1, sizeof t1);
    r.strMultiline(t2, sizeof t2);
    if (!r.ok()) return;
    if (!pageMessageFor(pageId)) return;
    memcpy(page.text, t1, sizeof t1);
    memcpy(page.text2, t2, sizeof t2);
    dirty_ |= Dirty::PAGE_TEXT;
}

void StcModel::onTitle(Reader& r) {
    uint16_t pageId = r.u16();
    char t1[kTitleLen + 1], t2[kTitleLen + 1];
    r.str(t1, sizeof t1);
    r.str(t2, sizeof t2);
    if (!r.ok()) return;
    if (!pageMessageFor(pageId)) return;
    memcpy(page.title, t1, sizeof t1);
    memcpy(page.rightTitle, t2, sizeof t2);
    dirty_ |= Dirty::TITLE;
}

}  // namespace stc

namespace stc {

void StcModel::onSlotMeters(Reader& r) {
    uint16_t pageId = r.u16();
    uint8_t n = r.count();
    uint16_t src[kSlots];
    for (uint8_t i = 0; i < kSlots; ++i) src[i] = static_cast<uint16_t>(MeterSource::NONE);
    for (uint8_t i = 0; i < n; ++i) {
        uint16_t v = r.u16();
        if (i < kSlots) src[i] = v;
    }
    if (!r.ok()) return;
    if (!pageMessageFor(pageId)) return;
    memcpy(page.meterSources, src, sizeof src);
    page.metersValid = true;
    dirty_ |= Dirty::SLOT_METERS;
}

}  // namespace stc
