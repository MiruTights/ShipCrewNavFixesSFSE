#pragma once
#include "runtime/patch-batch.h"
#include "runtime/addresses.h"
#include "runtime/load-error.h"
#include <string>

namespace Startup
{
/** @brief Estimate the enabled relays, including expansion TLS, before SFSE initializes the pool.
 * @param width Install five independent scalar clamps.
 * @param height Adjust both sandbox boundary checks.
 * @param slopes Verify the endpoint pair.
 * @param warp Intercept the home-ship failure decision.
 * @param local Copy verified local destinations.
 * @param audit Observe additional copies in Dev.
 */
inline size_t budget(bool width, bool height, bool slopes, bool warp, bool local, bool audit) noexcept
{
    // 22 route calls, 15 assembly calls, 5 wander calls and one early retry.
    size_t calls = 22 + 15 + 5 + 1 + (height ? 2 : 0) + (slopes ? 2 : 0) + (local ? 1 : 0);
#ifdef CREW_TRACE
    calls += 1 + (audit ? 2 : 0);
#else
    (void)audit;
#endif
#ifdef CREW_PROBE
    calls += 4;
#endif
    // Six scalar relays, two arc callbacks, neighbor observer, width and warp.
    const size_t stubs = 6 * 112 + 2 * 21 + 64 + (width ? 5 * 72 : 0) + (warp ? 16 : 0);
    return (calls * 14 + stubs + 256 + 63) & ~size_t(63);
}

/** @brief Prepare private relays and publish their entry points together at SFSE load time. */
struct Plan
{
    REL::Trampoline &pool;
    Batch batch;
    std::string warnings;
    DWORD tls = TLS_OUT_OF_INDEXES;
    bool committed = false;

    /** @brief Bind the private SFSE relay pool.
     * @param storage Trampoline initialized before relay allocation.
     */
    explicit Plan(REL::Trampoline &storage) : pool(storage) {}
    Plan(const Plan &) = delete;
    Plan &operator=(const Plan &) = delete;

    /** @brief Release the reserved slot only when no live entry point can reference it. */
    ~Plan()
    {
        if (!committed && batch.restored && tls != TLS_OUT_OF_INDEXES)
            TlsFree(tls);
    }

    /** @brief Report a requested feature that cannot run on this installation.
     * @param feature Subsystem and reason for skipping it.
     */
    void warn(const char *feature)
    {
        warnings += feature;
        warnings += "\r\n";
    }

    /** @brief Query the remaining private branch space. */
    size_t free_size() const noexcept
    {
        return pool.free_size();
    }

    /** @brief Reserve space before writing a relay, failing before publication on exhaustion.
     * @param n Required bytes.
     */
    void *allocate(size_t n)
    {
        if (n > free_size())
            throw std::runtime_error("Trampoline capacity exceeded");
        auto mem = pool.allocate(n);
        if (!mem)
            throw std::runtime_error("Trampoline allocation failed");
        return mem;
    }

    /** @brief Queue a five-byte call to a private absolute jump, matching CommonLib's call convention.
     * @param site Original call address validated by the subsystem.
     * @param fn Callback in the plugin.
     */
    template <size_t N, class F> void write_call(Address site, F fn)
    {
        static_assert(N == 5);
        std::array<std::uint8_t, 5> before{}, after{0xe8};
        std::memcpy(before.data(), reinterpret_cast<const void *>(site), 5);
        if (before[0] != 0xe8)
            throw std::runtime_error("Call changed during preparation");
        std::array<std::uint8_t, 14> relay{0xff, 0x25, 0, 0, 0, 0};
        const auto target = reinterpret_cast<Address>(fn);
        std::memcpy(relay.data() + 6, &target, sizeof(target));
        auto mem = allocate(relay.size());
        auto delta =
            static_cast<std::int64_t>(reinterpret_cast<Address>(mem)) - static_cast<std::int64_t>(site + 5);
        if (delta < INT32_MIN || delta > INT32_MAX)
            throw std::runtime_error("Call relay out of range");
        auto disp = static_cast<std::int32_t>(delta);
        std::memcpy(after.data() + 1, &disp, sizeof(disp));
        std::memcpy(mem, relay.data(), relay.size());
        if (!FlushInstructionCache(GetCurrentProcess(), mem, relay.size()))
            throw std::runtime_error("Cannot flush relay");
        batch.stage(site, before, after);
    }

    /** @brief Commit once, keeping callback storage alive if the OS cannot restore a modified site.
     * @param image Game image base for diagnostics.
     */
    bool commit(Address image) noexcept
    {
        // Do not accept a different E8 target introduced after the initial decode.
        for (const auto &patch : batch.pending())
            if (!AL::verified(patch.site - image, patch.before.data(), patch.size))
                return LoadError::fail("Unverified or changed hook site at RVA 0x%llX.",
                                       (unsigned long long)(patch.site - image));
        GameMemory memory;
        if (!batch.publish(memory))
        {
            if (!batch.restored)
            {
                HMODULE mod{};
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                   reinterpret_cast<LPCWSTR>(&LoadError::write), &mod);
            }
            return LoadError::fail("Hook publication failed at RVA 0x%llX. Rollback: %s. Page protection: %s.",
                                   static_cast<unsigned long long>(batch.failed - image),
                                   batch.restored ? "verified" : "incomplete, restart the game",
                                   batch.protectionIssue ? "restore failed" : "restored");
        }
        committed = true;
        if (batch.protectionIssue || !warnings.empty())
            LoadError::warning(warnings.c_str(), batch.protectionIssue);
        return true;
    }
};
} // namespace Startup
