#include "routes/partial-progress.h"
#include <cassert>
#include <cstdio>
#include <string_view>
#include <vector>
using namespace RouteGuard;
#include <sstream>
/** @brief Replay recorded cross-deck movement to check progress protection. */
int main()
{
    std::istringstream input(R"fixture(16
-1.3265053 25.726744 -2.0315135
-0.04570639 24.89355 -2.1963916
-0.37303078 18.029995 -2.3594759
-0.2290442 16.034517 -2.3592677
-0.4354389 13.596696 -2.3594756
-3.2233887 12.031458 -2.3594756
-3.5442057 11.676831 -2.3594756
-3.5655046 7.401437 -5.859475
-1.9257227 6.0815783 -5.859475
1.0644462 6.1698794 -5.859475
1.150909 10.739426 -5.8594756
0.6483758 11.657628 -5.828374
2.9186454 12.278474 -5.7662125
5.866016 12.186393 -5.8594747
8.059567 10.663253 -5.859474
8.059512 10.291577 -5.859475
-3.6129644 11.146598 -2.807531
7.8768015 12.362205 -5.859474
-1.3731172 13.648715 -2.3594756
)fixture");
    unsigned n = 0;
    assert((input >> n) && n == 16);
    auto read = [&]() {
        Point p{};
        assert(input >> p[0] >> p[1] >> p[2]);
        return p;
    };
    std::vector<Point> path(n);
    for (auto &p : path)
        p = read();
    auto here = read(), target = read(), candidate = read();
    auto decide = [&](Point h, Point incoming, Progress &state, bool on = true, unsigned now = 10640) {
        return PartialProgress::evaluate(path, h, target, incoming, state, now, on);
    };
    Progress saved{0, 1};
    auto old = decide(here, candidate, saved, false);
    assert(!old.keep && std::string_view(old.reason) == "no_deck_loss");
    auto d = decide(here, candidate, saved);
    std::printf("Replay v66 %s -> v67 %s along %.3f remaining %.3f offset %.3f gaps %.3f -> %.3f\n", old.reason,
                d.reason, d.along, d.remaining, d.offset, Distance(path.back(), target),
                Distance(candidate, target));
    assert(d.keep && std::string_view(d.reason) == "cross_deck_progress");
    assert(std::abs(d.along - 17.227188f) < .2f && std::abs(d.remaining - 23.891891f) < .2f);
    auto timestamp = saved.tick;
    assert(!decide(here, candidate, saved, true, 12241).keep);
    assert(!decide(here, candidate, saved, true, 14000).keep);
    assert(saved.tick == timestamp);
    assert(!decide(path[2], candidate, saved).keep);
    assert(!decide(here, target, saved).keep);
    auto minor = target;
    minor[2] += 3.5f;
    assert(!decide(here, minor, saved).keep);
    auto off = here;
    off[0] -= .4f;
    assert(!decide(off, candidate, saved).keep);
    Progress init{0, 1};
    assert(!decide(path[0], candidate, init).keep);
    assert(!decide(path.back(), candidate, init).keep);
    auto landing = decide(path[9], candidate, init, false);
    assert(landing.keep && std::string_view(landing.reason) == "deck_loss");
    auto end = path.back();
    path.back()[2] += 2;
    assert(!decide(here, candidate, saved).keep);
    path.back() = end;
    for (auto &p : path)
        p[2] = -p[2];
    here[2] = -here[2];
    target[2] = -target[2];
    candidate[2] = -candidate[2];
    init = {0, 1};
    assert(decide(here, candidate, init).keep);
    path.resize(5);
    assert(!decide(here, candidate, init).keep);
    puts("v67 replay, ascent, disabled, landing, stall and rejection cases OK");
}
