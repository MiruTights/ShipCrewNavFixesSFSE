#include "wander-center.h"
#include <cassert>
#include <limits>

int main()
{
    using namespace WanderCenter;
    const Position marker{-2.75f, 6.78f, -5.86f};
    const Position deck{-1.91f, 12.54f, -2.36f};
    const Position top{6.19f, 28.9f, 1.22f};
    assert(Supported(0x279291));
    assert(Supported(0x225B31));
    assert(!Supported(0xFE03780E));
    assert(Eligible(2, 2, marker, deck, deck));
    assert(Eligible(2, 2, marker, top, top));
    assert(!Eligible(2, 2, marker, deck, top));
    assert(!Eligible(5, 2, marker, top, top));
    assert(!Eligible(3, 2, marker, deck, deck));
    assert(!Eligible(2, 1, marker, deck, deck));
    assert(!Eligible(2, 2, {std::numeric_limits<float>::quiet_NaN(), 0, 0}, deck, deck));
    assert(!Eligible(2, 2, marker, {600, 0, 0}, {600, 0, 0}));
}
