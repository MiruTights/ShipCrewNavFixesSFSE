#include "sandbox/wander-center.h"
#include "recovery/recovery-policy.h"
#include <cassert>
/** @brief Verify the package restrictions for Wander handling. */
int main()
{
    using namespace WanderCenter;
    assert(Supported(0x279291) && Supported(0x225B31) && !Supported(0xFE03780E));
    assert(WanderPolicy::wait(2, 149, 0, true, false));
    assert(!WanderPolicy::wait(2, 150, 0, true, false));
    assert(!WanderPolicy::wait(2, 1, 0, true, true));
    assert(WanderPolicy::width(100, 1, .1f, true, true, 7, 7, 0));
    assert(!WanderPolicy::width(100, 1, .1f, true, true, 7, 8, 0));
    assert(!WanderPolicy::width(100, 1, .1f, true, true, 7, 7, 7));
}
