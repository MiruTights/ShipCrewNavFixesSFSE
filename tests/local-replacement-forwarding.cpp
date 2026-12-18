#include "runtime/native-adapter.h"
#include <array>
#include <cassert>
#include <bit>
#include <stdexcept>
#include <iostream>
/** @brief Local replacement callback type used by the forwarding test. */
using Local = bool (*)(void *, const void *, const void *, float, void *, void *);
static void *expectedFollower;
static const void *expectedRequest;
static const void *expectedSolution;
static void *expectedOutRequest;
static void *expectedOutSolution;
static unsigned expectedFloat, calls;

/**
 * @brief Simulate the native call and record the forwarded arguments.
 *
 * @param f Expected native follower pointer.
 * @param r Input request slot.
 * @param s Input solution slot.
 * @param parameter Floating point value checked for exact forwarding.
 * @param outR Destination request slot.
 * @param outS Destination solution slot.
 */
__declspec(noinline) bool Native(void *f, const void *r, const void *s, float parameter, void *outR, void *outS)
{
    assert(GetLastError() == 1234 && f == expectedFollower && r == expectedRequest && s == expectedSolution &&
           outR == expectedOutRequest && outS == expectedOutSolution &&
           std::bit_cast<unsigned>(parameter) == expectedFloat);
    ++calls;
    *static_cast<unsigned *>(outR) = 42;
    *static_cast<unsigned *>(outS) = 84;
    SetLastError(5678);
    return true;
}

/** @brief Verify that the local replacement preserves the native calling contract. */
int main()
{
    std::array<unsigned, 5> input{1, 2, 3, 4, 5};
    const auto unchanged = input;
    unsigned outR = 0, outS = 0;
    expectedFollower = &input[0];
    expectedRequest = &input[1];
    expectedSolution = &input[2];
    expectedOutRequest = &outR;
    expectedOutSolution = &outS;
    for (unsigned bits : {0x3F123456u, 0x80000000u, 0x7FC01234u})
    {
        expectedFloat = bits;
        SetLastError(1234);
        bool after = false;
        const bool result = NativeAdapter::Forward(
            static_cast<Local>(Native), [] { SetLastError(999); },
            [&](bool ok) {
                assert(ok && GetLastError() == 5678);
                after = true;
                SetLastError(777);
            },
            expectedFollower, expectedRequest, expectedSolution, std::bit_cast<float>(bits), expectedOutRequest,
            expectedOutSolution);
        assert(result && after && GetLastError() == 5678 && outR == 42 && outS == 84 && input == unchanged);
    }
    SetLastError(1234);
    expectedFloat = 0x3F123456u;
    assert(NativeAdapter::Forward(
        static_cast<Local>(Native), [] { throw std::runtime_error("observe-before"); },
        [](bool) { throw std::runtime_error("observe-after"); }, expectedFollower, expectedRequest,
        expectedSolution, std::bit_cast<float>(expectedFloat), expectedOutRequest, expectedOutSolution));
    assert(calls == 4 && GetLastError() == 5678);
    unsigned voidCalls = 0;
    SetLastError(55);
    NativeAdapter::Forward(
        [&](void *a, const void *b, const void *c) {
            assert(a == expectedFollower && b == expectedRequest && c == expectedSolution && GetLastError() == 55);
            ++voidCalls;
            SetLastError(66);
        },
        [] { SetLastError(1); }, [] { SetLastError(2); }, expectedFollower, expectedRequest, expectedSolution);
    assert(voidCalls == 1 && GetLastError() == 66 && input == unchanged);
    std::cout << "PASS: six-argument native forwarding, fourth float bits/XMM3 and fifth/sixth output pointers "
                 "intact; outputs/results/LastError preserved; adapter exceptions never skip or repeat native "
                 "calls; three-argument void installer unchanged\n";
}
