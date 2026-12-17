#pragma once
// Maya — the "Ear bus": how single mixer tracks reach the Maya on the master.
//
// WHY: a plugin on the master only gets the finished mix; FL has already summed the tracks, so no
// plugin can pick "the kick" back out of it. So a tiny second plugin, MAYA EAR, sits on each track
// that should move the picture (kick, bass, hats...). It analyses its track (the same 30 bands as
// Maya) and publishes them here under a NAME ("Kick", or FL's track name). Every Maya lists the live
// names; a listener picks one by name.
//
// HOW: Maya and Maya Ear are two different DLLs (two .vst3), so a plain global variable is not shared
// between them. A small memory-mapped file in the temp folder is: every plugin instance in every
// process maps the same pages (also bridged plugins in FL's separate process). Lock-free: each slot
// has one writer (the Ear that claimed it); readers copy atomics. Names use a sequence counter (odd
// while being written) so a reader never sees half a name.
//
// Maya's own "SEND TO A-D" (Maya on a track) publishes here too, under the names "Send A".."Send D".
//
// Layout changes: bump kBusVersion (the file name contains it), so old and new builds never misread
// each other: they simply don't see each other's Ears.
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include "Analysis.h"

namespace maya
{
constexpr uint32_t kBusMagic = 0x4d415941;   // "MAYA"
constexpr uint32_t kBusVersion = 1;
constexpr int kBusSlots = 32;
constexpr int kBusNameLen = 48;

struct BusSlot
{
    std::atomic<uint64_t> owner;        // random id of the instance that writes it, 0 = free
    std::atomic<int64_t> stampMs;       // last band write by the audio thread (steady clock, ms)
    std::atomic<int64_t> aliveMs;       // owner's heartbeat (its message thread): the plugin still exists,
                                        // even while FL's "smart disable" stops its audio
    std::atomic<int64_t> heardMs;       // last time a Maya listener read it (for the Ear's "heard" light)
    std::atomic<uint32_t> nameSeq;      // odd while the name is being written
    char name[kBusNameLen];
    BandArray bands;
};

struct BusShared
{
    uint32_t magic, version, slotCount, reserved;
    std::atomic<int64_t> viewerMs;      // last time any Maya picture rendered (for "Maya is open")
    BusSlot slots[kBusSlots];
};

static_assert (std::atomic<uint64_t>::is_always_lock_free && std::atomic<float>::is_always_lock_free,
               "the bus needs lock-free atomics (they live in shared memory)");

/// One live (or recently live) entry, as a reader sees it.
struct BusEntry
{
    juce::String name;
    bool live = false;       // audio written within the last 300 ms (else: exists but silent / disabled)
};

class EarBus
{
public:
    /// Opens (creates if needed) the bus file. `file` empty = the default one in the temp folder.
    explicit EarBus (const juce::File& file = {});
    ~EarBus();

    bool isOpen() const { return shared != nullptr; }
    static juce::File defaultFile();

    // ---- Writer side (Maya Ear, or Maya with SEND) ----
    /// Claims a slot (or keeps the one it has). Returns the slot index or -1 (bus full / not open).
    int claim (uint64_t ownerId);
    void release (uint64_t ownerId);
    /// Writes the name of the slot this owner holds (message thread).
    void setName (uint64_t ownerId, const juce::String& name);
    /// The bands to write into (audio thread). Null if this owner holds no slot right now.
    BandArray* bandsFor (uint64_t ownerId);
    bool holdsSlot (uint64_t ownerId) const { return slotOf (ownerId) >= 0; }
    void touch (uint64_t ownerId, int64_t now);       // audio thread, after writing the bands
    void heartbeat (uint64_t ownerId);                // message thread, a few times a second
    /// True if a Maya listener read this owner's slot within the last second.
    bool isHeard (uint64_t ownerId) const;
    bool isViewerOpen() const;

    // ---- Reader side (Maya) ----
    /// All named slots whose plugin still exists (unique names, sorted).
    std::vector<BusEntry> list() const;
    /// Sums the bands of every live slot with this name into `out`. Returns false if none is live.
    bool read (const juce::String& name, float* out);
    void markViewer();

    static uint64_t newOwnerId();

private:
    int slotOf (uint64_t ownerId) const;
    juce::String nameOf (const BusSlot&) const;

    std::unique_ptr<juce::MemoryMappedFile> map;
    BusShared* shared = nullptr;
    mutable std::atomic<int> cachedSlot { -1 };
};
} // namespace maya
