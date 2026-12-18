#include "search/trial-input.h"
#include "search/retry-policy.h"
#include <cassert>
#include <cstdio>
/** @brief Exercise independent retry evidence and progressive prefix timing. */
int main()
{
    using namespace RetryPolicy;
    static_assert(prepare(true, 1, false) && !prepare(false, 1, false));
    static_assert(prepare(false, 3, false) && !prepare(true, 3, true));
    static_assert(!finish(false, 3, false) && finish(false, 3, true) && finish(true, 3, false));
    static_assert(!finish(true, 0, true));
    Evidence e{};
    e.total = 5;
    e.before = 1;
    e.mesh = 42;
    e.count = 12;
    for (unsigned i = 0; i < 5; ++i)
        e.saved[i] = {42, uint16_t(100 + i), {}, i % 3, 0};
    auto original = e.saved;
    assert(e.matches({original.data(), 5}));
    assert(!e.matches({original.data(), 4}));
    original[2].side = 0;
    assert(!e.matches({original.data(), 5}));
    TrialInput::Trial t{};
    assert(e.copyWithout(t, 0, 1) == 0);
    assert(e.copyWithout(t, 1, 2) == 3);
    assert(t.keys[0].same(e.saved[0]) && t.keys[1].same(e.saved[3]) && t.keys[2].same(e.saved[4]));
    assert(e.copyWithout(t, 3, 0) == 4 && t.keys[0].same(e.saved[0]));
    assert(e.copyWithout(t, 4, 5) == 4);
    puts("v79 trial isolation and progressive fallback passed");
}
