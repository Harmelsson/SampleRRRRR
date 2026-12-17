#include "EarBus.h"
#include <algorithm>
#include <cstring>
#include <random>
#include <vector>

namespace maya
{
namespace
{
constexpr int64_t kLiveMs = 300;        // a slot not written for this long reads as silence
constexpr int64_t kListedMs = 3000;     // no heartbeat for this long = the plugin is gone (dropped from the list)
constexpr int64_t kStealMs = 5000;      // ... and its slot may be taken by a new Ear (crash, no release)
}

juce::File EarBus::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("MayaEarBus-v" + juce::String ((int) kBusVersion) + ".bin");
}

EarBus::EarBus (const juce::File& fileIn)
{
    const auto file = fileIn == juce::File() ? defaultFile() : fileIn;
    const auto size = (int64_t) sizeof (BusShared);
    // The file must already be long enough: juce::MemoryMappedFile clips the range to the file's
    // current size (an empty new file = nothing mapped; this broke the bus on Windows in v0.3's
    // first build), and on POSIX a mapping past the end faults. A short file is nobody's yet, so
    // it is simply (re)written with zeros (all-zero = a valid, empty bus).
    if (file.getSize() < size)
    {
        juce::FileOutputStream os (file);
        if (! os.openedOk())
            return;
        os.setPosition (0);
        std::vector<char> zeros ((size_t) size, 0);
        os.write (zeros.data(), zeros.size());
        os.flush();
    }
    if (file.getSize() < size)
        return;
    map = std::make_unique<juce::MemoryMappedFile> (file, juce::Range<juce::int64> (0, (juce::int64) size), juce::MemoryMappedFile::readWrite, false);
    if (map->getData() == nullptr || (int64_t) map->getSize() < size)
    {
        map.reset();
        return;
    }
    shared = static_cast<BusShared*> (map->getData());
    if (shared->magic != kBusMagic || shared->version != kBusVersion || shared->slotCount != (uint32_t) kBusSlots)
    {
        // New (zero) or foreign content: start clean. All-zero is a valid state for every field.
        std::memset (static_cast<void*> (shared), 0, sizeof (BusShared));
        shared->version = kBusVersion;
        shared->slotCount = (uint32_t) kBusSlots;
        shared->magic = kBusMagic;
    }
}

EarBus::~EarBus() = default;

uint64_t EarBus::newOwnerId()
{
    std::random_device rd;
    uint64_t id = 0;
    while (id == 0)
        id = ((uint64_t) rd() << 32) ^ (uint64_t) rd() ^ (uint64_t) juce::Time::getHighResolutionTicks();
    return id;
}

int EarBus::slotOf (uint64_t ownerId) const
{
    if (shared == nullptr || ownerId == 0)
        return -1;
    const int c = cachedSlot.load();
    if (c >= 0 && shared->slots[c].owner.load() == ownerId)
        return c;
    for (int i = 0; i < kBusSlots; ++i)
        if (shared->slots[i].owner.load() == ownerId)
        {
            cachedSlot.store (i);
            return i;
        }
    return -1;
}

int EarBus::claim (uint64_t ownerId)
{
    if (shared == nullptr)
        return -1;
    if (const int s = slotOf (ownerId); s >= 0)
        return s;
    const auto now = nowMs();
    // 1. A free slot. 2. Otherwise one whose owner went silent long ago (crashed / removed without release).
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < kBusSlots; ++i)
        {
            auto& s = shared->slots[i];
            uint64_t cur = s.owner.load();
            const bool candidate = pass == 0 ? cur == 0 : now - s.aliveMs.load() > kStealMs;
            if (candidate && s.owner.compare_exchange_strong (cur, ownerId))
            {
                for (auto& b : s.bands) b.store (0.0f);
                s.stampMs.store (0);
                s.aliveMs.store (now);
                s.heardMs.store (0);
                cachedSlot.store (i);
                return i;
            }
        }
    return -1;
}

void EarBus::release (uint64_t ownerId)
{
    if (const int s = slotOf (ownerId); s >= 0)
    {
        auto& slot = shared->slots[s];
        slot.stampMs.store (0);
        slot.aliveMs.store (0);
        uint64_t cur = ownerId;
        slot.owner.compare_exchange_strong (cur, 0);
    }
    cachedSlot.store (-1);
}

void EarBus::setName (uint64_t ownerId, const juce::String& name)
{
    const int s = slotOf (ownerId);
    if (s < 0)
        return;
    auto& slot = shared->slots[s];
    const auto utf8 = name.trim().substring (0, kBusNameLen - 1).toStdString();
    slot.nameSeq.fetch_add (1);   // odd: writing
    std::atomic_thread_fence (std::memory_order_seq_cst);
    char buf[kBusNameLen] {};
    std::memcpy (buf, utf8.data(), std::min (utf8.size(), (size_t) kBusNameLen - 1));
    std::memcpy (slot.name, buf, kBusNameLen);
    std::atomic_thread_fence (std::memory_order_seq_cst);
    slot.nameSeq.fetch_add (1);   // even: done
}

juce::String EarBus::nameOf (const BusSlot& slot) const
{
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const uint32_t a = slot.nameSeq.load();
        if ((a & 1u) != 0)
            continue;
        char buf[kBusNameLen];
        std::atomic_thread_fence (std::memory_order_seq_cst);
        std::memcpy (buf, slot.name, kBusNameLen);
        std::atomic_thread_fence (std::memory_order_seq_cst);
        if (slot.nameSeq.load() == a)
        {
            buf[kBusNameLen - 1] = 0;
            return juce::String::fromUTF8 (buf);
        }
    }
    return {};
}

BandArray* EarBus::bandsFor (uint64_t ownerId)
{
    const int s = slotOf (ownerId);
    return s >= 0 ? &shared->slots[s].bands : nullptr;
}

void EarBus::touch (uint64_t ownerId, int64_t now)
{
    if (const int s = slotOf (ownerId); s >= 0)
        shared->slots[s].stampMs.store (now);
}

void EarBus::heartbeat (uint64_t ownerId)
{
    if (const int s = slotOf (ownerId); s >= 0)
        shared->slots[s].aliveMs.store (nowMs());
}

bool EarBus::isHeard (uint64_t ownerId) const
{
    const int s = slotOf (ownerId);
    return s >= 0 && nowMs() - shared->slots[s].heardMs.load() < 1000;
}

bool EarBus::isViewerOpen() const
{
    return shared != nullptr && nowMs() - shared->viewerMs.load() < 1000;
}

void EarBus::markViewer()
{
    if (shared != nullptr)
        shared->viewerMs.store (nowMs());
}

std::vector<BusEntry> EarBus::list() const
{
    std::vector<BusEntry> out;
    if (shared == nullptr)
        return out;
    const auto now = nowMs();
    for (int i = 0; i < kBusSlots; ++i)
    {
        const auto& s = shared->slots[i];
        if (s.owner.load() == 0)
            continue;
        if (now - s.aliveMs.load() > kListedMs)
            continue;
        const auto age = now - s.stampMs.load();
        const auto n = nameOf (s);
        if (n.isEmpty())
            continue;
        auto it = std::find_if (out.begin(), out.end(), [&] (const BusEntry& e) { return e.name == n; });
        if (it == out.end())
            out.push_back ({ n, age < kLiveMs });
        else
            it->live = it->live || age < kLiveMs;
    }
    std::sort (out.begin(), out.end(), [] (const BusEntry& a, const BusEntry& b) { return a.name.compareNatural (b.name) < 0; });
    return out;
}

bool EarBus::read (const juce::String& name, float* out)
{
    for (int k = 0; k < kBands; ++k)
        out[k] = 0.0f;
    if (shared == nullptr || name.isEmpty())
        return false;
    const auto now = nowMs();
    bool any = false;
    for (int i = 0; i < kBusSlots; ++i)
    {
        auto& s = shared->slots[i];
        if (s.owner.load() == 0 || now - s.stampMs.load() > kLiveMs)
            continue;
        if (! nameOf (s).equalsIgnoreCase (name))
            continue;
        // Several Ears with one name (e.g. "Drums" on three tracks) are heard as one: their energies add.
        for (int k = 0; k < kBands; ++k)
            out[k] += s.bands[(size_t) k].load (std::memory_order_relaxed);
        s.heardMs.store (now);
        any = true;
    }
    return any;
}
} // namespace maya
