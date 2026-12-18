#include "requests/actor-history.h"
#include <cassert>
#include <iostream>
/** @brief Test record identifying an actor history entry. */
struct Entry
{
    unsigned actorID{};
    std::uintptr_t request{};
    std::uint64_t serial{};
};

/** @brief Verify actor history lookup, replacement and isolation. */
int main()
{
    static ActorHistory<Entry, 128> requests;
    for (unsigned i = 1; i <= 3; ++i)
    {
        auto key = 100000 + i;
        requests.Register({1, key, i});
        for (unsigned j = 1; j <= 1800; ++j)
            requests.Register({2 + j % 27, j, 100 + j});
        assert(requests.Find(key) && requests.Find(key)->serial == i);
    }
    requests.Forget(100001);
    assert(!requests.Find(100001));
    requests.Register({5, 100002, 20000});
    assert(requests.Find(100002)->actorID == 5);
    requests.Forget(100002);
    assert(!requests.Find(100002));
    assert(requests.Find(100003)->serial == 3);
    ActorHistory<Entry, 2, 2> small;
    small.Register({1, 1, 1});
    small.Register({2, 2, 2});
    small.Register({1, 3, 3});
    small.Register({1, 4, 4});
    assert(!small.Find(1) && small.Find(2) && small.Find(3));
    small.Register({3, 5, 5});
    assert(!small.Find(2) && small.Find(3) && small.Find(5));
    std::cout << "PASS per-actor history, reuse, eviction\n";
}
