#include "config/navigation-scope.h"
#include <cassert>
#include <type_traits>

int main()
{
    using namespace NavigationScope;
    struct Layout
    {
        unsigned OffsetFormType = 1, OffsetFormId = 2, OffsetCellFlags = 3, OffsetCellDescriptor = 4,
                 OffsetInteriorKind = 5;
    } layout;
    unsigned memory[32]{};
    auto read = [&](std::uintptr_t p, auto &value) {
        if (p >= 32)
            return false;
        value = static_cast<std::remove_reference_t<decltype(value)>>(memory[p]);
        return true;
    };
    auto sample = [&]() { return identify(10, layout, read); };
    memory[11] = 0x49;
    memory[12] = 0xff001234;
    memory[13] = 1;
    memory[14] = 20;
    memory[25] = 1;
    const auto cabin = sample();
    assert(cabin.ship);
    Evidence evidence{};
    assert(!evidence.permits(true));
    evidence.add(cabin);
    evidence.add(cabin);
    assert(evidence.permits(true) && !evidence.permits(false));
    auto other = cabin;
    ++other.id;
    evidence.add(other);
    assert(!evidence.permits(true));
    memory[13] = 0;
    Evidence exterior{};
    exterior.add(sample());
    assert(!exterior.permits(true));
    memory[13] = 1;
    memory[25] = 2;
    assert(!sample().ship);
    memory[25] = 1;
    memory[12] = 123;
    assert(!sample().ship);
    memory[12] = cabin.id;
    memory[14] = 100;
    assert(!sample().ship);
    memory[14] = 20;
    memory[11] = 0x4a;
    assert(!sample().address);
    assert(!identify(0, layout, read).ship);
}
