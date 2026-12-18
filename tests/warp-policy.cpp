#include "recovery/warp-policy.h"
#include <cassert>
#include <cstdio>

/** @brief Check warp thresholds, configuration parsing and encoded branch targets. */
int main()
{
    using namespace WarpPolicy;
    assert(parse("-1") == -1 && parse("0") == 0 && parse("5") == 5);
    for (auto bad : {"", "-2", "2x", "invalid", "2147483648"})
        assert(parse(bad) == -1);
    unsigned checks = 0;
    for (auto limit : {-1, 0, 1, 3, 5, 10})
        for (unsigned threshold : {0u, 3u, 7u})
            for (auto home : {false, true})
                for (auto forced : {false, true})
                    for (unsigned n = 0; n < 12; ++n)
                    {
                        bool expected = n >= threshold || forced;
                        if (home && limit >= 0)
                            expected = limit > 0 && n >= unsigned(limit);
                        assert(allow(limit, home, n, threshold, forced) == expected);
                        ++checks;
                    }
    Block bytes{};
    constexpr std::uintptr_t site = 0x141ACD511;
    for (auto slot : {site - 4096, site + 4096})
    {
        assert(encode(bytes, site, slot));
        std::int32_t disp{};
        std::memcpy(&disp, bytes.data() + 8, 4);
        assert(site + 12 + disp == slot);
        assert(bytes[14] == 0x74 && site + 16 + bytes[15] == 0x141ACD576);
        assert(bytes[16] == 0x90 && site + bytes.size() == 0x141ACD522);
    }
    assert(!encode(bytes, site, site + 0x80000010));
    assert(!encode(bytes, site, site - 0x80000010));
    std::printf("PASS %u warp decisions, config parsing, callback displacement and native branches\n", checks);
}
