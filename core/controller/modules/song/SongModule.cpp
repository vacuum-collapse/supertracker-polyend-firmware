#include "SongModule.h"

#include "app/Host.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"
#include "ui/common/PadNotes.h"

#include "display.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

SongModule songModule;

static constexpr uint32_t kSelectIntervalMs = 50;  // SONG_OP SELECT at most 20 per second
static constexpr uint32_t kRefreshIntervalMs = 100; // stock songPlayerRefreshTimer
static constexpr int32_t kDefaultBpm100 = 13000;   // stock DEFAULT_TEMPO (Delete on the tempo)
static constexpr uint32_t kMaxTempoBpm = 800;      // stock Sequencer::MAX_TEMPO (tempo bar scale)

enum PlayLabels : uint8_t
{
    kLabelsStopped,
    kLabelsSong,
    kLabelsPattern,
};

//==================================================================================================================
// handlers (stock style: static functions reaching the module through its global)

static void functSoftButton(uint8_t button, uint8_t state)
{
    songModule.softButton(button, state);
}
static void functEncoder(int16_t value)
{
    songModule.jog(value);
}
static void functArrow(uint8_t button)
{
    songModule.arrow(button);
}
static void functPlay()
{
    songModule.playKey();
}
static void functRec()
{
    songModule.recKey();
}
static void functDelete()
{
    songModule.deleteKey();
}
static void functInsert()
{
    songModule.insertKey();
}
static void functCopy()
{
    songModule.copyKey();
}
static void functShift(uint8_t state)
{
    songModule.shiftKey(state);
}
static void functSong(uint8_t state)
{
    songModule.songKey(state);
}

//==================================================================================================================
void SongModule::initDisplayControls()
{
    // stock gSongEdit.cpp order: frame, tempo bar, labels + strip, song player (background) last
    frame.init(FocusFrame::kColumns);

    strControlProperties prop1;
    prop1.y = 29;
    prop1.w = 800 / 8 - 3;
    prop1.style = controlStyleValue_0_100 | controlStyleBackground |
                  (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    prop1.h = 394;
    prop1.x = (800 / 8) * 7 + 1;
    tempoBar = display.createControl<cBar>(&prop1);

    bar.init();

    StcSongPlayer::initData(playerData);
    strControlProperties prop;
    prop.data = nullptr;
    prop.x = 0 + 1;
    prop.y = 29;
    prop.w = ((800 / 8) * 7) - 3;
    prop.h = 394;
    prop.style = controlStyleBackground | controlStyleVerticalText |
                 (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    songPlayer = display.createControl<StcSongPlayer>(&prop);
}

void SongModule::start(uint32_t options)
{
    (void)options;
    StcModel& m = hostModel();

    titleBar->setTitle("Song");
    titleBar->setRightLabel("");
    trackLabel[0] = 0;
    titleBar->show();

    pressedSongButton = false;
    exitOnButtonRelease = false;
    selectPending = false;
    localMoved = false;
    adoptHostSelection = false;
    hostSelectionDeferred = false;
    lastFollowSlot = -1;
    tapCount = 0;
    tapActive = false;
    playLabelState = 0xFF;
    if (place == kPlaceMatrix && !editMode)
    {
        place = kPlaceList;
    }
    matrixSel = false;

    uint16_t len = songLength();
    selected = m.song.selected < len ? m.song.selected : (len > 0 ? len - 1 : 0);
    if (cursorTrack >= m.trackCount())
    {
        cursorTrack = 0;
    }

    // the dirty bits may be from other screens: everything is drawn from the model now
    m.takeDirty(Dirty::SONG | Dirty::PATTERNS | Dirty::TRACKS | Dirty::PROJECT | Dirty::TRANSPORT);

    ip->setPotObj(interfacePot0, functEncoder, false); // stock: no jog acceleration on the Song screen
    for (uint8_t b = interfaceButton0; b <= interfaceButton7; b++)
    {
        ip->setButtonObj(b, functSoftButton);
    }
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    ip->setButtonObj(interfaceButtonRec, buttonPress, functRec);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonInsert, buttonPress, functInsert);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functDelete);
    ip->setButtonObj(interfaceButtonCopy, buttonPress, functCopy);
    ip->setButtonObj(interfaceButtonShift, functShift);
    ip->setButtonObj(interfaceButtonSong, functSong);
    PadNotes::install(ip);

    display.setControlData(songPlayer, &playerData);
    refreshAll();
}

void SongModule::stop()
{
    PadNotes::releaseAll();
    // a selection move not reported yet goes out now
    if (selectPending)
    {
        hostModel().out.sendSongOp(SongOp::SELECT, selected, 0);
        selectPending = false;
    }
}

void SongModule::onSessionChanged(bool active)
{
    (void)active;
}

void SongModule::overlayClosed()
{
    playLabelState = 0xFF;
    refreshLabels();
    display.synchronizeRefresh();
}

uint16_t SongModule::songLength() const
{
    return hostModel().songLength();
}

//==================================================================================================================
void SongModule::update()
{
    StcModel& m = hostModel();
    uint32_t now = hostNowMs();

    PadNotes::update();

    uint32_t d = m.takeDirty(Dirty::SONG | Dirty::PATTERNS | Dirty::TRACKS | Dirty::PROJECT | Dirty::TRANSPORT);
    bool throttleOver = (uint32_t)(now - lastPlayerRefreshMs) >= kRefreshIntervalMs;
    bool list = listDirty && throttleOver; // a playhead change held back by the refresh interval
    bool labels = false;
    bool tempo = false;

    if (d & Dirty::SONG)
    {
        uint16_t len = songLength();
        bool recentLocal = localMoved && (uint32_t)(now - localMoveMs) < kLocalMoveGuardMs;
        if (adoptHostSelection || (!selectPending && !recentLocal))
        {
            selected = m.song.selected;
            adoptHostSelection = false;
            hostSelectionDeferred = false;
        }
        else
        {
            // held back by a local move: the host's selection is taken once the guard is over (below)
            hostSelectionDeferred = true;
        }
        if (len == 0)
        {
            selected = 0;
        }
        else if (selected >= len)
        {
            selected = len - 1;
        }
        list = true;
    }
    // A SONG that came during a local move (the app moved its song cursor meanwhile): once the guard is over and
    // our own SELECT went out, the model holds the host's latest selection, which answers it.
    if (hostSelectionDeferred && !selectPending && (uint32_t)(now - localMoveMs) >= kLocalMoveGuardMs)
    {
        hostSelectionDeferred = false;
        uint16_t len = songLength();
        uint16_t want = m.song.selected < len ? m.song.selected : (len > 0 ? len - 1 : 0);
        if (want != selected)
        {
            selected = want;
            list = true;
        }
    }
    if (d & (Dirty::PATTERNS | Dirty::TRACKS))
    {
        list = true;
    }
    if (d & Dirty::PROJECT)
    {
        tempo = true;
        labels = true; // Undo follows CAN_UNDO
    }
    if (d & Dirty::TRANSPORT)
    {
        labels = true;
        tempo = true;
        // stock update(): out of edit mode the selection follows the playing slot
        if (followingPlayhead())
        {
            uint8_t icon;
            int32_t slot = playingSlot(icon);
            if (slot >= 0 && slot != lastFollowSlot)
            {
                lastFollowSlot = slot;
                selected = (uint16_t)slot;
            }
        }
        else
        {
            lastFollowSlot = -1;
        }
        if (m.transport.flags & TransportFlags::PLAYING)
        {
            // the playhead line: at most every 100 ms (stock refresh timer)
            if (throttleOver)
            {
                list = true;
            }
            else
            {
                listDirty = true;
            }
        }
        else
        {
            list = true;
        }
    }

    // coalesced SELECT
    if (selectPending && (uint32_t)(now - lastSelectMs) >= kSelectIntervalMs)
    {
        if (m.out.sendSongOp(SongOp::SELECT, selected, 0))
        {
            selectPending = false;
            lastSelectMs = now;
        }
    }

    tapTempoUpdate();

    if (list)
    {
        refreshList();
    }
    if (labels)
    {
        refreshLabels();
    }
    if (tempo)
    {
        refreshTempo();
    }
    if (list || labels || tempo)
    {
        display.synchronizeRefresh();
    }
}

//==================================================================================================================
// drawing

void SongModule::refreshAll()
{
    playLabelState = 0xFF;
    bar.clear();
    refreshLabels();
    bar.show();
    refreshTempo();
    refreshList();
    refreshFocus();
    display.synchronizeRefresh();
}

bool SongModule::followingPlayhead() const
{
    const TransportState& t = hostModel().transport;
    return !editMode && (t.flags & TransportFlags::PLAYING) && (t.flags & TransportFlags::SONG_MODE);
}

// the slot that plays and its icon: song mode = TRANSPORT.songSlot (play icon); pattern mode = the selected slot
// if it holds the playing pattern, else the first slot that does (loop icon, stock findSlotWithPattern)
int32_t SongModule::playingSlot(uint8_t& icon) const
{
    const StcModel& m = hostModel();
    const TransportState& t = m.transport;
    icon = StcSongPlayer::kIconNone;
    if (!(t.flags & TransportFlags::PLAYING))
    {
        return -1;
    }
    uint16_t len = songLength();
    if (t.flags & TransportFlags::SONG_MODE)
    {
        icon = StcSongPlayer::kIconPlay;
        return t.songSlot < len ? t.songSlot : -1;
    }
    icon = StcSongPlayer::kIconLoop;
    if (selected < len && m.songSlot(selected) == t.patternId)
    {
        return selected;
    }
    for (uint16_t i = 0; i < len; i++)
    {
        if (m.songSlot(i) == t.patternId)
        {
            return i;
        }
    }
    return -1;
}

void SongModule::ensureVisible()
{
    uint16_t len = songLength();
    const uint16_t rows = StcSongPlayer::kRows;
    // stock list: the frame stays off the first / last row unless the list ends there
    if (selected < top + 1)
    {
        top = selected > 0 ? selected - 1 : 0;
    }
    else if (selected + 2 > top + rows)
    {
        top = selected + 2 - rows;
    }
    uint16_t maxTop = len > rows ? len - rows : 0;
    if (top > maxTop)
    {
        top = maxTop;
    }
}

void SongModule::fillPlayerData()
{
    const StcModel& m = hostModel();
    StcSongPlayer::Data& d = playerData;
    uint16_t len = songLength();

    ensureVisible();

    // matrix: every track while they fit (stock columns up to 16 tracks, narrower columns up to kMaxCols);
    // past that a window of kMaxCols columns following the matrix cursor
    uint16_t tracks = m.trackCount();
    StcSongPlayer::layoutFor(tracks, d.lay);
    windowCols = d.lay.wide ? d.lay.cols : StcSongPlayer::kTracks;
    if (cursorTrack >= tracks)
    {
        cursorTrack = tracks > 0 ? tracks - 1 : 0;
    }
    if (tracks <= windowCols)
    {
        trackStart = 0;
    }
    else if (cursorTrack < trackStart)
    {
        trackStart = cursorTrack;
    }
    else if (cursorTrack >= trackStart + windowCols)
    {
        trackStart = cursorTrack - windowCols + 1;
    }
    if (tracks > windowCols && trackStart > tracks - windowCols)
    {
        trackStart = tracks - windowCols;
    }
    uint16_t windowTracks = tracks > trackStart ? tracks - trackStart : 0;
    if (windowTracks > windowCols)
    {
        windowTracks = windowCols;
    }
    d.colStart = trackStart;
    d.tracksTotal = tracks;
    if (d.lay.wide)
    {
        windowTracks = 0; // the stock part draws nothing (stages 2 and 3 are the narrow matrix's)
        for (uint8_t c = 0; c < d.lay.cols; c++)
        {
            const TrackInfo* t = m.track(trackStart + c);
            d.colName[c] = t != nullptr ? t->name : nullptr;
            d.colMuted[c] = (t != nullptr && (t->flags & TrackFlags::MUTE)) ? 1 : 0;
        }
    }
    d.base.normalTracksCount = windowTracks < 8 ? windowTracks : 8;
    d.base.midiTracksCount = windowTracks > 8 ? windowTracks - 8 : 0;
    for (uint8_t i = 0; i < 16; i++)
    {
        const TrackInfo* t = (i < windowTracks) ? m.track(trackStart + i) : nullptr;
        char* name = i < 8 ? d.normalNames[i] : d.midiNames[i - 8];
        uint8_t& mute = i < 8 ? d.normalMute[i] : d.midiMute[i - 8];
        if (t != nullptr)
        {
            strncpy(name, t->name, kTrackNameLen);
            name[kTrackNameLen] = 0;
            mute = (t->flags & TrackFlags::MUTE) ? 1 : 0;
        }
        else
        {
            name[0] = 0;
            mute = 0;
        }
    }

    // rows
    d.total = len;
    d.top = top;
    d.rows = (uint8_t)(len > top ? (len - top < StcSongPlayer::kRows ? len - top : StcSongPlayer::kRows) : 0);
    d.selectedRow = (selected >= top && selected < top + d.rows) ? (int16_t)(selected - top) : -1;

    uint8_t icon;
    int32_t playing = playingSlot(icon);
    const SongState& s = m.song;
    bool hasLoop = s.loopStart != 0xFFFF && s.loopEnd != 0xFFFF;
    uint16_t loop0 = hasLoop ? (s.loopStart < s.loopEnd ? s.loopStart : s.loopEnd) : 0;
    uint16_t loop1 = hasLoop ? (s.loopStart < s.loopEnd ? s.loopEnd : s.loopStart) : 0;

    for (uint8_t i = 0; i < d.rows; i++)
    {
        uint16_t slot = top + i;
        uint16_t pid = m.songSlot(slot);
        const PatternInfo* p = m.patternById(pid);
        int index = m.patternIndexById(pid);
        StcSongPlayer::Row& r = d.row[i];
        r.slot = slot;
        r.patternNumber = index >= 0 ? (uint16_t)(index + 1) : 0;
        r.icon = (playing >= 0 && (uint16_t)playing == slot) ? icon : (uint8_t)StcSongPlayer::kIconNone;
        r.inLoop = hasLoop && slot >= loop0 && slot <= loop1;
        r.loopFirst = r.inLoop && slot == loop0;
        r.loopLast = r.inLoop && slot == loop1;
        if (p != nullptr)
        {
            strncpy(r.name, p->name, StcSongPlayer::kNameLen);
            r.name[StcSongPlayer::kNameLen] = 0;
        }
        else
        {
            r.name[0] = 0;
        }

        // matrix cells: PatternInfo.usedMask (first 32 tracks), shifted to the window
        uint32_t used = (p != nullptr && trackStart < 32) ? (p->usedMask >> trackStart) : 0;
        d.normalMask[i] = (uint8_t)(used & 0xFF);
        d.midiMask[i] = (uint8_t)((used >> 8) & 0xFF);
        d.songData[i] = (uint8_t)(i + 1);
        if (d.lay.wide)
        {
            for (uint8_t c = 0; c < d.lay.cols; c++)
            {
                uint16_t track = trackStart + c;
                uint8_t cell = StcSongPlayer::kCellEmpty;
                if (track >= 32)
                {
                    cell = StcSongPlayer::kCellUnknown; // usedMask covers tracks 0..31
                }
                else if (p != nullptr && (p->usedMask & (1u << track)))
                {
                    cell = d.colMuted[c] ? StcSongPlayer::kCellMuted : StcSongPlayer::kCellUsed;
                }
                d.cells[i][c] = cell;
            }
        }
    }
    d.base.songLength = d.rows;
    d.list.length = d.rows;

    // playhead line in the matrix
    const TransportState& t = m.transport;
    d.base.progress.isPlaying = 0;
    d.base.progress.trackPreview = 255;
    if (playing >= 0 && (uint16_t)playing >= top && (uint16_t)playing < top + d.rows)
    {
        const PatternInfo* pp = m.patternById(t.patternId);
        uint16_t plen = (pp != nullptr && pp->length > 0) ? pp->length : 64;
        d.base.progress.isPlaying = 1;
        d.base.progress.currentSongPosition = (uint8_t)(playing - top);
        d.base.progress.patternLength = 128; // positionInPattern scaled to 0..127 (the stock fields are 8 bit)
        d.base.progress.positionInPattern = (uint8_t)(((uint32_t)(t.row < plen ? t.row : plen - 1) * 128) / plen);
    }

    // focus
    d.isEditMode = editMode ? 1 : 0;
    d.base.isListActive = place == kPlaceList ? 1 : 0;
    d.cursorCol = (cursorTrack >= trackStart && cursorTrack < trackStart + windowCols)
                    ? (int16_t)(cursorTrack - trackStart) : (int16_t)-1;
    // the matrix frame: the selection rectangle (or the cursor cell), clipped to the visible rows and columns
    d.selRow0 = -1;
    uint16_t s0, t0, s1, t1;
    matrixRect(s0, t0, s1, t1);
    uint16_t lastCol = trackStart + windowCols - 1;
    if (tracks > 0 && lastCol > tracks - 1)
    {
        lastCol = tracks - 1;
    }
    if (place == kPlaceMatrix && d.rows > 0 && tracks > 0 && s1 >= top && s0 < top + d.rows && t1 >= trackStart &&
        t0 <= lastCol)
    {
        d.selRow0 = (int16_t)((s0 > top ? s0 : top) - top);
        d.selRow1 = (int16_t)((s1 < top + d.rows - 1 ? s1 : top + d.rows - 1) - top);
        d.selCol0 = (int16_t)((t0 > trackStart ? t0 : trackStart) - trackStart);
        d.selCol1 = (int16_t)((t1 < lastCol ? t1 : lastCol) - trackStart);
    }
    d.base.selection.isActive = d.selRow0 >= 0 ? 1 : 0;
    d.base.selection.startSongPosition = (uint8_t)(d.selRow0 >= 0 ? d.selRow0 : 0);
    d.base.selection.patternSelectionLength = (uint8_t)(d.selRow0 >= 0 ? d.selRow1 - d.selRow0 + 1 : 1);
    d.base.selection.startTrack = (uint8_t)(d.selRow0 >= 0 ? d.selCol0 : 0);
    d.base.selection.trackSelectionLength = (uint8_t)(d.selRow0 >= 0 ? d.selCol1 - d.selCol0 + 1 : 1);
}

void SongModule::matrixRect(uint16_t& s0, uint16_t& t0, uint16_t& s1, uint16_t& t1) const
{
    uint16_t len = songLength();
    uint16_t tracks = hostModel().trackCount();
    uint16_t as = matrixSel ? anchorSlot : selected;
    uint16_t at = matrixSel ? anchorTrack : cursorTrack;
    if (len > 0 && as > len - 1)
    {
        as = len - 1;
    }
    if (tracks > 0 && at > tracks - 1)
    {
        at = tracks - 1;
    }
    s0 = as < selected ? as : selected;
    s1 = as < selected ? selected : as;
    t0 = at < cursorTrack ? at : cursorTrack;
    t1 = at < cursorTrack ? cursorTrack : at;
}

void SongModule::clearMatrixSelection()
{
    matrixSel = false;
}

void SongModule::refreshTrackLabel()
{
    // narrow columns without names, or a window of the tracks: the title's right label says which track the
    // matrix cursor is on and which tracks are shown
    const StcModel& m = hostModel();
    const StcSongPlayer::Data& d = playerData;
    char text[sizeof(trackLabel)];
    text[0] = 0;
    uint16_t tracks = d.tracksTotal;
    bool window = d.lay.wide && tracks > d.lay.cols;
    const TrackInfo* t = m.track(cursorTrack);
    bool cursorName = d.lay.wide && (!d.lay.names || window) && place == kPlaceMatrix && t != nullptr;
    if (window && cursorName)
    {
        snprintf(text, sizeof(text), "%u-%u/%u %u.%s", (unsigned)(trackStart + 1),
                 (unsigned)(trackStart + d.lay.cols), (unsigned)tracks, (unsigned)(cursorTrack + 1), t->name);
    }
    else if (window)
    {
        snprintf(text, sizeof(text), "Tracks %u-%u of %u", (unsigned)(trackStart + 1),
                 (unsigned)(trackStart + d.lay.cols), (unsigned)tracks);
    }
    else if (cursorName)
    {
        snprintf(text, sizeof(text), "%u. %s", (unsigned)(cursorTrack + 1), t->name);
    }
    if (strcmp(text, trackLabel) != 0)
    {
        strcpy(trackLabel, text);
        titleBar->setRightLabel(trackLabel);
    }
}

void SongModule::refreshList()
{
    fillPlayerData();
    refreshTrackLabel();
    display.setControlData(songPlayer, &playerData);
    display.setControlShow(songPlayer);
    display.refreshControl(songPlayer);
    lastPlayerRefreshMs = hostNowMs();
    listDirty = false;
}

void SongModule::refreshLabels()
{
    const StcModel& m = hostModel();
    const TransportState& t = m.transport;

    uint8_t state = kLabelsStopped;
    if (t.flags & TransportFlags::PLAYING)
    {
        state = (t.flags & TransportFlags::SONG_MODE) ? kLabelsSong : kLabelsPattern;
    }
    if (state != playLabelState)
    {
        playLabelState = state;
        switch (state)
        {
            case kLabelsSong:
                bar.setSlot(0, "Loop", "Pattern");
                bar.setSlot(1, "Stop", "");
                break;
            case kLabelsPattern:
                bar.setSlot(0, "Continue", "Song");
                bar.setSlot(1, "Stop", "");
                break;
            default:
                bar.setSlot(0, "Play", "Pattern");
                bar.setSlot(1, "Play", "Song");
                break;
        }
    }

    bar.setSlot(2, "Undo");
    bar.setState(2, (editMode && (m.project.flags & ProjectFlags::CAN_UNDO)) ? SoftButtonBar::kActive
                                                                               : SoftButtonBar::kInactive);
    bar.setSlot(3, "Add", ui->isShiftPressed() ? "Empty Slot" : "Slot");
    bar.setState(3, editMode ? SoftButtonBar::kActive : SoftButtonBar::kInactive);
    bar.setSlot(4, "Delete", "Slot");
    bar.setState(4, editMode ? SoftButtonBar::kActive : SoftButtonBar::kInactive);
    bar.setSlot(5, "Pattern");
    bar.setSpan(5, 2);
    bar.setArrows(5, true);
    bar.setState(5, editMode ? SoftButtonBar::kActive : SoftButtonBar::kInactive);

    if (tapActive && tapCount > 1)
    {
        snprintf(tapText, sizeof(tapText), "TAP %d/4", tapCount);
        bar.setTop(7, tapText);
    }
    else
    {
        bar.setTop(7, "Tempo");
    }
    // tenths, rounded (123.45 BPM -> "123.5 BPM", as the app rounds), not cut
    uint32_t bpm10 = (m.project.bpm100 + 5) / 10;
    snprintf(tempoText, sizeof(tempoText), "%u.%u BPM", (unsigned)(bpm10 / 10), (unsigned)(bpm10 % 10));
    bar.setBottom(7, tempoText);
    bar.refresh();
}

void SongModule::refreshTempo()
{
    uint32_t bpm100 = hostModel().project.bpm100;
    int value = (int)((bpm100 / 100) * 100 / kMaxTempoBpm);
    display.setControlValue(tempoBar, value);
    display.setControlShow(tempoBar);
    display.refreshControl(tempoBar);
    refreshLabels();
}

void SongModule::refreshFocus()
{
    // stock activateLabelsBorder(): the frame only on the tempo; the list and matrix highlight themselves
    if (place == kPlaceTempo)
    {
        frame.setFocus(7);
        frame.show();
    }
    else
    {
        frame.hide();
    }
    refreshList();
}

void SongModule::setPlace(uint8_t newPlace)
{
    if (newPlace == kPlaceMatrix && !editMode)
    {
        newPlace = kPlaceList;
    }
    if (newPlace != kPlaceMatrix)
    {
        clearMatrixSelection();
    }
    place = newPlace;
    refreshFocus();
    display.synchronizeRefresh();
}

//==================================================================================================================
// actions

void SongModule::setSelection(int32_t slot)
{
    uint16_t len = songLength();
    if (len == 0)
    {
        return;
    }
    if (slot < 0)
    {
        slot = 0;
    }
    if (slot > len - 1)
    {
        slot = len - 1;
    }
    if ((uint16_t)slot == selected)
    {
        return;
    }
    selected = (uint16_t)slot;
    selectPending = true;
    localMoved = true;
    localMoveMs = hostNowMs();
    refreshList();
    display.synchronizeRefresh();
}

void SongModule::moveSelection(int32_t delta, bool clampStep)
{
    // stock changeSongPositionSelection(): blocked out of edit mode while playing, at most 5 per jog event
    if (!editMode && (hostModel().transport.flags & TransportFlags::PLAYING))
    {
        return;
    }
    if (clampStep)
    {
        if (delta > 5)
        {
            delta = 5;
        }
        if (delta < -5)
        {
            delta = -5;
        }
    }
    setSelection((int32_t)selected + delta);
}

void SongModule::changePattern(int16_t delta)
{
    if (!editMode || songLength() == 0)
    {
        return;
    }
    hostModel().out.sendSongOp(SongOp::PATTERN_DELTA, selected, delta);
}

void SongModule::changeTempo(int32_t tenths)
{
    tapTempoEnd(); // stock: a tempo change ends the tap
    hostModel().out.sendTransportOp(TransportOp::BPM_DELTA10, tenths);
}

void SongModule::playPatternAction()
{
    StcModel& m = hostModel();
    const TransportState& t = m.transport;
    if (!(t.flags & TransportFlags::PLAYING))
    {
        uint16_t pid = m.songSlot(selected);
        if (pid != 0xFFFF)
        {
            m.out.sendPatternOp(PatternOp::SELECT, pid, 0);
        }
        m.out.sendTransportOp(TransportOp::PLAY_PATTERN, 0);
    }
    else if (t.flags & TransportFlags::SONG_MODE)
    {
        // "Loop / Pattern": keep playing the current pattern, looped
        m.out.sendPatternOp(PatternOp::SELECT, t.patternId, 0);
        m.out.sendTransportOp(TransportOp::PLAY_PATTERN, t.row);
    }
    else
    {
        // "Continue / Song": the song from the slot of the playing pattern
        uint8_t icon;
        int32_t slot = playingSlot(icon);
        m.out.sendTransportOp(TransportOp::PLAY_SONG, slot >= 0 ? slot : (int32_t)selected);
    }
}

void SongModule::playSongAction()
{
    StcModel& m = hostModel();
    if (m.transport.flags & TransportFlags::PLAYING)
    {
        m.out.sendTransportOp(TransportOp::STOP);
    }
    else
    {
        m.out.sendTransportOp(TransportOp::PLAY_SONG, (int32_t)selected);
    }
}

void SongModule::tapTempo()
{
    // stock tapTempo_tap(): the count only drives the label; every tap goes to the host
    hostModel().out.sendTransportOp(TransportOp::TAP_TEMPO);
    uint32_t now = hostNowMs();
    tapActive = true;
    if (tapCount == 0)
    {
        tapCount = 1;
        tapStartMs = now;
    }
    else
    {
        tapCount++;
        if ((uint32_t)(now - tapStartMs) >= 1000u * (tapCount + 1))
        {
            tapTempoEnd();
        }
        else if (tapCount >= 4)
        {
            tapTempoEnd();
        }
    }
    refreshLabels();
    display.synchronizeRefresh();
}

void SongModule::tapTempoUpdate()
{
    if (tapActive && tapCount > 0 && (uint32_t)(hostNowMs() - tapStartMs) >= 1000u * (tapCount + 1))
    {
        tapTempoEnd();
        refreshLabels();
        display.synchronizeRefresh();
    }
}

void SongModule::tapTempoEnd()
{
    tapCount = 0;
    tapActive = false;
}

void SongModule::moveMatrix(int16_t dTrack)
{
    uint16_t tracks = hostModel().trackCount();
    int32_t t = (int32_t)cursorTrack + dTrack;
    if (t < 0)
    {
        t = 0;
    }
    if (tracks > 0 && t > tracks - 1)
    {
        t = tracks - 1;
    }
    cursorTrack = (uint16_t)t;
    refreshList();
    display.synchronizeRefresh();
}

// Arrows on the matrix (edit mode; stock walkOnSongPlayer): without Shift they move the cell cursor (and end a
// selection), Right past the last track goes to the list; with Shift the cursor corner moves and the rectangle
// between it and the anchor (the cursor cell when Shift + the first arrow was pressed) is selected.
void SongModule::matrixArrow(uint8_t button, bool shift)
{
    uint16_t tracks = hostModel().trackCount();
    uint16_t len = songLength();
    if (shift && !matrixSel)
    {
        matrixSel = true;
        anchorSlot = selected;
        anchorTrack = cursorTrack;
    }
    else if (!shift)
    {
        matrixSel = false;
    }
    switch (button)
    {
        case interfaceButtonUp:
        case interfaceButtonDown:
        {
            int32_t to = (int32_t)selected + (button == interfaceButtonUp ? -1 : 1);
            if (len > 0 && to >= 0 && to < len)
            {
                setSelection(to); // redraws
                return;
            }
            break;
        }
        case interfaceButtonLeft:
            if (cursorTrack > 0)
            {
                moveMatrix(-1);
                return;
            }
            break;
        case interfaceButtonRight:
            if (cursorTrack + 1 < tracks)
            {
                moveMatrix(1);
                return;
            }
            if (!shift)
            {
                setPlace(kPlaceList);
                return;
            }
            break;
        default: break;
    }
    refreshList(); // the selection may have started or ended
    display.synchronizeRefresh();
}

//==================================================================================================================
// inputs

void SongModule::softButton(uint8_t button, uint8_t state)
{
    if (exitOnButtonRelease)
    {
        return;
    }
    bool shift = ui->isShiftPressed();
    StcModel& m = hostModel();

    if (button == interfaceButton7)
    {
        // stock functTempo: the first press focuses, then each press is a tap
        if (state == buttonPress)
        {
            if (place == kPlaceTempo)
            {
                tapTempo();
            }
            else
            {
                setPlace(kPlaceTempo);
            }
        }
        return;
    }

    if (state != buttonPress)
    {
        return;
    }

    switch (button)
    {
        case interfaceButton0: playPatternAction(); break;
        case interfaceButton1: playSongAction(); break;
        case interfaceButton2:
            if (editMode && (m.project.flags & ProjectFlags::CAN_UNDO))
            {
                m.out.sendCommand("undo");
            }
            break;
        case interfaceButton3:
            if (editMode && songLength() > 0)
            {
                m.out.sendSongOp(shift ? SongOp::INSERT_NEW : SongOp::INSERT_COPY, selected, 0);
                adoptHostSelection = true; // the host selects the new slot
                selectPending = false;
                setPlace(kPlaceList);
            }
            break;
        case interfaceButton4:
            if (editMode && songLength() > 0)
            {
                m.out.sendSongOp(SongOp::REMOVE, selected, 0);
                adoptHostSelection = true;
                selectPending = false;
                setPlace(kPlaceList);
            }
            break;
        case interfaceButton5:
        case interfaceButton6:
            if (editMode)
            {
                int16_t step = shift ? 10 : 1;
                changePattern(button == interfaceButton5 ? -step : step);
                setPlace(kPlaceList);
            }
            break;
        default: break;
    }
}

void SongModule::jog(int16_t value)
{
    bool shift = ui->isShiftPressed();
    switch (place)
    {
        case kPlaceList:
            if (shift)
            {
                changePattern(value);
            }
            else
            {
                moveSelection(value, true);
            }
            break;
        case kPlaceTempo: changeTempo(shift ? value : value * 10); break;
        default: break;
    }
}

void SongModule::arrow(uint8_t button)
{
    if (exitOnButtonRelease)
    {
        return;
    }
    bool shift = ui->isShiftPressed();
    uint16_t tracks = hostModel().trackCount();

    switch (button)
    {
        case interfaceButtonUp:
        case interfaceButtonDown:
        {
            int8_t dir = button == interfaceButtonUp ? -1 : 1;
            if (place == kPlaceMatrix && editMode)
            {
                matrixArrow(button, shift);
            }
            else if (place == kPlaceTempo)
            {
                changeTempo((shift ? 1 : 10) * -dir);
            }
            else
            {
                moveSelection(dir, false);
            }
            break;
        }
        case interfaceButtonLeft:
            if (!editMode)
            {
                if (place == kPlaceTempo)
                {
                    setPlace(kPlaceList);
                }
            }
            else if (place == kPlaceMatrix)
            {
                matrixArrow(button, shift);
            }
            else if (place == kPlaceList)
            {
                if (tracks > 0)
                {
                    // stock: the matrix cursor starts on the last track (of the window)
                    uint16_t last = trackStart + windowCols - 1;
                    cursorTrack = last < tracks ? last : tracks - 1;
                    setPlace(kPlaceMatrix);
                }
            }
            else
            {
                setPlace(kPlaceList);
            }
            break;
        case interfaceButtonRight:
            if (!editMode)
            {
                if (place == kPlaceList)
                {
                    setPlace(kPlaceTempo);
                }
            }
            else if (place == kPlaceMatrix)
            {
                matrixArrow(button, shift);
            }
            else if (place == kPlaceList)
            {
                setPlace(kPlaceTempo);
            }
            break;
        default: break;
    }
}

void SongModule::playKey()
{
    // stock functPlayAction: Play = song from the slot / stop, Shift + Play = pattern (soft button 0)
    if (ui->isShiftPressed())
    {
        playPatternAction();
    }
    else
    {
        playSongAction();
        if (ui->isButtonPressed(interfaceButtonSong))
        {
            exitOnButtonRelease = true; // Song + Play: back to the previous screen on release
        }
    }
}

void SongModule::recKey()
{
    editMode = !editMode;
    if (!editMode && place == kPlaceMatrix)
    {
        place = kPlaceList;
        clearMatrixSelection();
    }
    refreshLabels();
    refreshFocus();
    display.synchronizeRefresh();
}

void SongModule::deleteKey()
{
    StcModel& m = hostModel();
    switch (place)
    {
        case kPlaceList:
            if (editMode && songLength() > 0)
            {
                m.out.sendSongOp(SongOp::REMOVE, selected, 0);
                adoptHostSelection = true;
                selectPending = false;
            }
            break;
        case kPlaceTempo:
            tapTempoEnd();
            m.out.sendTransportOp(TransportOp::SET_BPM100, kDefaultBpm100);
            break;
        case kPlaceMatrix:
            // stock: clear the selected tracks' data in the selected slots' patterns (protocol 1.3)
            if (editMode && songLength() > 0 && m.trackCount() > 0)
            {
                uint16_t s0, t0, s1, t1;
                matrixRect(s0, t0, s1, t1);
                m.out.sendSongRangeOp(SongRangeOp::CLEAR, s0, t0, s1, t1);
            }
            break;
        default: break;
    }
}

void SongModule::copyKey()
{
    // stock functCopyPaste (edit mode, the matrix): Copy = the selection (or the cursor cell) to the host's
    // song-block clipboard; Shift + Copy = paste it with its top-left corner on the selection's top-left cell (the
    // cursor cell without a selection). The host answers with a TOAST (and PATTERNS after a paste); the list and
    // tempo places have no Copy, as stock.
    StcModel& m = hostModel();
    if (!editMode || place != kPlaceMatrix || songLength() == 0 || m.trackCount() == 0)
    {
        return;
    }
    uint16_t s0, t0, s1, t1;
    matrixRect(s0, t0, s1, t1);
    if (ui->isShiftPressed())
    {
        m.out.sendSongRangeOp(SongRangeOp::PASTE, s0, t0, s0, t0);
    }
    else
    {
        m.out.sendSongRangeOp(SongRangeOp::COPY, s0, t0, s1, t1);
    }
}

void SongModule::insertKey()
{
    // Shift + Insert = Home
    if (ui->isShiftPressed() && place != kPlaceTempo)
    {
        if (!editMode && (hostModel().transport.flags & TransportFlags::PLAYING))
        {
            return;
        }
        if (matrixSel)
        {
            clearMatrixSelection(); // stock playerHome ends the selection
            refreshList();
            display.synchronizeRefresh();
        }
        setSelection(0);
    }
}

void SongModule::shiftKey(uint8_t state)
{
    if (state == buttonPress || state == buttonRelease)
    {
        bar.setBottom(3, state == buttonPress ? "Empty Slot" : "Slot");
        bar.refresh();
        display.synchronizeRefresh();
    }
}

void SongModule::songKey(uint8_t state)
{
    // stock functSwitchModeSong: press = momentary tempo focus; held while the tempo already had the focus, or
    // Song + Play: back to the previous screen on release
    if (state == buttonPress)
    {
        ui->reportScreenAgain(ui->isShiftPressed());
        if (place == kPlaceTempo)
        {
            return;
        }
        pressedSongButton = true;
        lastPlace = place;
        setPlace(kPlaceTempo);
    }
    else if (state == buttonHold)
    {
        if (!pressedSongButton)
        {
            exitOnButtonRelease = true;
        }
    }
    else if (state == buttonRelease)
    {
        if (pressedSongButton)
        {
            place = lastPlace;
        }
        pressedSongButton = false;
        if (exitOnButtonRelease)
        {
            exitOnButtonRelease = false;
            ScreenId prev = ui->getPreviousScreen();
            if (prev != ScreenId::standby && prev != ScreenId::device && prev != ScreenId::song)
            {
                ui->openScreen(prev);
                return;
            }
        }
        setPlace(place);
    }
}

} // namespace stc
