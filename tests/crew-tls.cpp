#include <Windows.h>
#include <winternl.h>
#include <cassert>
#include <cstdio>
#include <thread>
#include "runtime/radius-source-stub.h"

static_assert(offsetof(TEB, TlsSlots) == CrewTls::slots);
static_assert(offsetof(TEB, TlsExpansionSlots) == CrewTls::expansion);
static_assert(TLS_MINIMUM_AVAILABLE == CrewTls::fixedCount);

/** @brief Run a self-contained copy of the plugin's generated code in the test process.
 * @param bytes Test function ending in a return instruction.
 */
static uintptr_t evaluate(const CrewTls::Bytes &bytes)
{
    auto p = VirtualAlloc(nullptr, bytes.size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(p);
    std::memcpy(p, bytes.data(), bytes.size());
    DWORD previous{};
    assert(VirtualProtect(p, bytes.size(), PAGE_EXECUTE_READ, &previous));
    assert(FlushInstructionCache(GetCurrentProcess(), p, bytes.size()));
    auto result = reinterpret_cast<uintptr_t (*)()>(p)();
    assert(VirtualFree(p, 0, MEM_RELEASE));
    return result;
}

/** @brief Compare the generated slot reader and width gate against Windows TLS.
 * @param slot Index owned by the current test.
 * @param expected Thread-specific marker and scalar bits.
 */
static void verify(DWORD slot, uintptr_t expected)
{
    CrewTls::Bytes read;
    CrewTls::load(read, slot);
    read.push_back(0xc3);
    assert(evaluate(read) == expected);
    for (unsigned len : {8, 9})
    {
        // Set EAX to 42 and carry to one. The clamp increments EAX if the marker is set.
        CrewTls::Bytes gate{0xb8, 42, 0, 0, 0, 0xf9};
        auto guard = CrewTls::widthGate(slot, static_cast<uint8_t>(len));
        gate.insert(gate.end(), guard.begin(), guard.end());
        gate.insert(gate.end(), {0xff, 0xc0});
        gate.insert(gate.end(), len - 2, 0x90);
        gate.insert(gate.end(), {0x9d, 0x83, 0xd0, 0, 0xc3});
        assert(evaluate(gate) == 43 + int(bool(expected >> 32)));
    }
}

/** @brief Exercise low slots, the expansion boundary and untouched worker threads. */
int main()
{
    std::vector<DWORD> owned;
    for (;;)
    {
        DWORD slot = TlsAlloc();
        assert(slot != TLS_OUT_OF_INDEXES);
        owned.push_back(slot);
        if (slot >= 130)
            break;
    }
    for (auto slot : owned)
    {
        if (slot != owned.front() && slot != 63 && slot != 64 && slot != 65 && slot != owned.back())
            continue;
        constexpr uintptr_t ship = uintptr_t(1) << 32;
        constexpr uintptr_t radius = 0x3ec00000;
        for (auto v : {uintptr_t(0), radius, ship, ship | radius})
        {
            assert(TlsSetValue(slot, reinterpret_cast<void *>(v)));
            verify(slot, v);
        }
        std::thread worker([slot] {
            verify(slot, 0);
            assert(TlsSetValue(slot, reinterpret_cast<void *>(radius)));
            verify(slot, radius);
        });
        worker.join();
        verify(slot, ship | radius);
        printf("PASS TLS %lu: ship, radius, both widths, worker isolation\n", slot);
    }
    for (auto slot : owned)
        assert(TlsFree(slot));
}
