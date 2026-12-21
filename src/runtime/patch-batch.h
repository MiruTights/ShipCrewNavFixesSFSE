#pragma once
#include <Windows.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <stdexcept>
#include <limits>

namespace Startup
{
using Address = std::uintptr_t;

/** @brief Byte-for-byte record of one validated game site. Relays live outside the game image. */
struct Patch
{
    Address site{};
    std::array<std::uint8_t, 32> before{}, after{};
    size_t size{};
    DWORD protection{}, nextProtection{};
    size_t firstPage{};
};

/** @brief A single load-time publication batch. No allocation or callbacks during publication. */
class Batch
{
    std::vector<Patch> edits;

  public:
    /** @brief Inspect original bytes before any page is made writable. */
    const auto &pending() const noexcept
    {
        return edits;
    }
    Address failed{};
    bool restored = true;

    /** @brief Save both versions of a non-overlapping instruction range.
     * @param site Address already checked by the corresponding subsystem.
     * @param original Expected bytes at the time of publication.
     * @param replacement Complete replacement, including any padding.
     */
    template <size_t N>
    void stage(Address site, const std::array<std::uint8_t, N> &original,
               const std::array<std::uint8_t, N> &replacement)
    {
        static_assert(N && N <= 32);
        for (const auto &e : edits)
            if (site < e.site + e.size && e.site < site + N)
                throw std::runtime_error("Overlapping hook sites");
        Patch p{};
        p.site = site;
        p.size = N;
        std::memcpy(p.before.data(), original.data(), N);
        std::memcpy(p.after.data(), replacement.data(), N);
        edits.push_back(p);
    }

    /** @brief Recheck every site before writing. Restore in reverse order if publication fails.
     * @param memory Access policy for game code or a test buffer. All operations must be noexcept.
     */
    template <class Memory> bool publish(Memory &memory) noexcept
    {
        size_t opened = 0, touched = 0;
        for (auto &e : edits)
        {
            failed = e.site;
            if (!memory.matches(e, e.before.data()) || !memory.open(e))
                break;
            ++opened;
        }
        bool ok = opened == edits.size();
        if (ok)
        {
            for (auto &e : edits)
            {
                failed = e.site;
                if (!memory.matches(e, e.before.data()))
                {
                    ok = false;
                    break;
                }
                ++touched;
                if (!memory.put(e, e.after.data()) || !memory.matches(e, e.after.data()))
                {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok)
            while (touched)
            {
                auto &e = edits[--touched];
                if (!memory.put(e, e.before.data()) || !memory.matches(e, e.before.data()))
                    restored = false;
            }
        // More than one hook may share a page. Unwind protection changes in stack order.
        while (opened)
            if (!memory.close(edits[--opened]))
                protectionIssue = true;
        return ok;
    }
    bool protectionIssue{};
};

/** @brief Windows code page access. Keep independent protection values for sites spanning two pages. */
struct GameMemory
{
    /** @brief Compare a staged range with the mapped bytes.
     * @param p Site to inspect.
     * @param bytes Expected instruction sequence.
     */
    bool matches(const Patch &p, const void *bytes) const noexcept
    {
        return std::memcmp(reinterpret_cast<const void *>(p.site), bytes, p.size) == 0;
    }
    /** @brief Temporarily enable writes.
     * @param p Site retaining the original protection.
     */
    bool open(Patch &p) const noexcept
    {
        p.firstPage = (std::min)(p.size, size_t(4096 - (p.site & 4095)));
        if (!VirtualProtect(reinterpret_cast<void *>(p.site), p.firstPage, PAGE_EXECUTE_READWRITE, &p.protection))
            return false;
        if (p.firstPage < p.size &&
            !VirtualProtect(reinterpret_cast<void *>(p.site + p.firstPage), p.size - p.firstPage,
                            PAGE_EXECUTE_READWRITE, &p.nextProtection))
        {
            DWORD previous{};
            VirtualProtect(reinterpret_cast<void *>(p.site), p.firstPage, p.protection, &previous);
            return false;
        }
        return true;
    }
    /** @brief Publish or revert one prepared change and synchronize the instruction cache.
     * @param p Open site.
     * @param bytes Replacement or saved bytes.
     */
    bool put(const Patch &p, const void *bytes) const noexcept
    {
        auto dst = reinterpret_cast<void *>(p.site);
        std::memcpy(dst, bytes, p.size);
        return FlushInstructionCache(GetCurrentProcess(), dst, p.size) != 0;
    }
    /** @brief Restore a site's original access rights.
     * @param p Previously opened site.
     */
    bool close(const Patch &p) const noexcept
    {
        DWORD prev{};
        bool second = p.firstPage == p.size || VirtualProtect(reinterpret_cast<void *>(p.site + p.firstPage),
                                                              p.size - p.firstPage, p.nextProtection, &prev);
        return VirtualProtect(reinterpret_cast<void *>(p.site), p.firstPage, p.protection, &prev) && second;
    }
};
} // namespace Startup
