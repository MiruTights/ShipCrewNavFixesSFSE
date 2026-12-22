/**
 * @file global-retry.inl
 * @brief Run a global search with temporary exclusions and retain the native fallback.
 */
// Included inside HookGraph. Scratch controls may change the trial input. Roll back failed outputs before
// calling the native fallback.
#include "runtime/addresses.h"
segment.triedPortal = false;
bool found = false;
bool fallbackToNative = false;
// Eligibility uses a mesh witnessed in this segment or the native rejection list.
const bool eligibleForPreflight = EdgeEligibility::align && attempt >= 2 && pending.serial && pending.retry.ship &&
                                  pending.retry.cabin && pending.request == segment.retryRequest &&
                                  EdgeEligibility::mode1(pending, context);
bool standaloneTrial = false;
if (usePortal || eligibleForPreflight)
{
    auto port = usePortal ? portalTicket->portal : CorridorFeedback::Portal{};
    auto ctl = reinterpret_cast<uintptr_t>(controls);
    auto *outputFaces = static_cast<TrialInput::Array *>(triangles);
    auto *outputLinks = static_cast<TrialInput::Array *>(exclusions);
    auto *nativeExclusions = static_cast<TrialInput::Array *>(const_cast<void *>(badNodes));
    auto controlSource = Ptr(ctl + 8);
    TrialInput::Trial trial;
    // The +0x238 pointer is captured by the native constructor before HookGraph.
    // The wrapper's fourth argument is also the writable post-filter output.
    const bool layout =
        ctl && Ptr(ctl) == g_base + AL::at<479524> && controlSource &&
        Ptr(ctl + AL::abi.OffsetSearchControlExclusions) == badNodeArray &&
        Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextRequest) == pending.request &&
        outputFaces && outputLinks && nativeExclusions && !outputFaces->size && !outputLinks->size &&
        Matches(CallSite{AL::Sites::SearchBegin, AL::at<135671>}) &&
        Matches(CallSite{AL::Sites::SearchEnd, AL::at<72276>});
    bool portalReady = layout && usePortal && trial.prepare(*nativeExclusions, port);
    unsigned preflightStart = 0, preflightEnd = 0, addedExclusions = 0;
    if (layout && eligibleForPreflight && (portalReady || !usePortal) && nativeExclusions->size <= 128 &&
        nativeExclusions->size <= nativeExclusions->capacity &&
        (!nativeExclusions->size || nativeExclusions->data))
    {
        if (!usePortal)
        {
            trial.previous = nativeExclusions->size;
            if (trial.previous)
                std::memcpy(trial.keys.data(), reinterpret_cast<void *>(nativeExclusions->data),
                            trial.previous * sizeof(TrialInput::Key));
            trial.input = {trial.previous, unsigned(trial.keys.size()), nativeExclusions->arena,
                           reinterpret_cast<uintptr_t>(trial.keys.data())};
            port.mesh =
                segment.routeMesh ? segment.routeMesh->stamp.mesh : (trial.previous ? trial.keys[0].mesh : 0);
        }
        addedExclusions = EdgeEligibility::preflight(pending, context, start, goal, trial, port.mesh,
                                                     preflightStart, preflightEnd);
        standaloneTrial = !usePortal && addedExclusions;
    }
#ifdef CREW_TRACE
    if (pending.serial)
        Flight::log(pending.actorID, pending.serial, "GLOBAL_INPUT",
                    "attempt=%u ticket=%d layout=%d ready=%d standalone=%d extra=%u", unsigned(attempt),
                    int(usePortal), int(layout), int(portalReady), int(standaloneTrial), addedExclusions);
#endif
#ifdef CREW_PROBE
    if (pending.serial)
        RouteProbe::log(pending, "GLOBAL_INPUT", "attempt=%u ticket=%d layout=%d ready=%d standalone=%d extra=%u",
                        unsigned(attempt), int(usePortal), int(layout), int(portalReady), int(standaloneTrial),
                        addedExclusions);
#endif
    if (portalReady || standaloneTrial)
    {
        const auto initialExclusions = trial.input.size;
        const auto retryStarted = GetTickCount64();
        for (unsigned trialNumber = 1; trialNumber <= (!standaloneTrial && RetryHistory::sequential ? 5u : 1u);
             ++trialNumber)
        {
            retryRound = trialNumber;
            // Independent native controls. Never shallow-copy native caches, refcounts or self pointers.
            alignas(16) std::array<std::byte, CrewABI::profile.SizeSearchController> tmp{};
            auto addr = reinterpret_cast<uintptr_t>(tmp.data());

            /** @brief Native initializer for temporary search controls. */
            using Init = void *(*)(void *, uintptr_t, uintptr_t, const void *);
            reinterpret_cast<Init>(g_base + AL::at<135671>)(tmp.data(), pending.request, controlSource,
                                                            &trial.input);

            /** @brief Owner of the controls allocated for a global retry. */
            struct ReleaseControls
            {
                void *ctl;

                /** @brief Release temporary controls when leaving the retry. */
                ~ReleaseControls()
                {
                    reinterpret_cast<void (*)(void *)>(g_base + AL::at<72276>)(ctl);
                }
            } releaseControls{tmp.data()};
            // 0x26C3AAD..0x26C3AE3: scalar search limits set after construction.
            std::memcpy(tmp.data() + AL::abi.OffsetSearchControlLimits,
                        reinterpret_cast<const void *>(ctl + AL::abi.OffsetSearchControlLimits), 0x11);
            const bool bound = Ptr(addr) == Ptr(ctl) && Ptr(addr + AL::abi.OffsetSearchControlExclusions) ==
                                                            reinterpret_cast<uintptr_t>(&trial.input);
            if (bound)
            {
                segment.triedPortal = usePortal;
                auto retryGates = EdgeEligibility::retainExclusions && usePortal &&
                                          trial.input.size <= trial.keys.size() &&
                                          trial.input.size > trial.previous
                                      ? std::span<const TrialInput::Key>(trial.keys)
                                            .subspan(trial.previous, trial.input.size - trial.previous)
                                      : std::span<const TrialInput::Key>{};
                found = runGraph(tmp.data(), retryGates);
                auto reason = TrialInput::check(
                    found, *outputFaces, *outputLinks, port, standaloneTrial ? preflightStart : segment.startFace,
                    standaloneTrial ? preflightEnd : segment.endFace, trial.previous, nativeExclusions->size);
                if (trialNumber > 1 && (!reason || std::string_view(reason) == "post_filter") &&
                    RetryHistory::repeat(trial, *outputLinks, initialExclusions))
                    reason = "repeated_edge";
                if (usePortal)
                {
                    auto live = CaptureFeedbackMesh(port);
                    if (!live || *live != portalTicket->stamp)
                        reason = "mesh_changed";
                }
                if (!reason && addedExclusions &&
                    RetryHistory::repeat(trial, *outputLinks, initialExclusions - addedExclusions))
                    reason = "excluded";
                if (!reason && FindPending(pending.request).serial != pending.serial)
                    reason = "stale";
#ifdef CREW_TRACE
                Flight::log(pending.actorID, pending.serial, "GLOBAL_TRIAL", "turn=%u count=%u result=%s",
                            trialNumber, outputFaces->size, reason ? reason : "accepted");
#endif
#ifdef CREW_PROBE
                RouteProbe::log(pending, "GLOBAL_TRIAL", "turn=%u count=%u result=%s", trialNumber,
                                outputFaces->size, reason ? reason : "accepted");
#endif
                bool retryPostFilter = false;
                if (reason && usePortal && RetryHistory::sequential && std::string_view(reason) == "post_filter" &&
                    trialNumber < 5 && GetTickCount64() - retryStarted < 250 &&
                    Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextRequest) ==
                        pending.request)
                {
                    Location retryGoal{};
                    if (Read(pending.request + AL::abi.OffsetRequestGoal, retryGoal) &&
                        RequestIdentity::Same(retryGoal, pending.goal))
                        retryPostFilter = RetryHistory::accumulate(trial, *nativeExclusions, port.mesh,
                                                                   portalTicket->stamp.faceCount) > 0;
                }
                if (reason)
                {
                    segment.preparedSearch.reset();
                    TrialInput::rollback(*outputFaces, *outputLinks, *nativeExclusions, trial);
                    fallbackToNative = true;
                    if (retryPostFilter)
                        continue;
                }
                else
                {
                    fallbackToNative = false;
                    for (auto &k : retryGates)
                        segment.retryGates[segment.retryGateCount++] = {k.mesh, k.face, k.side};
                }
            }
            break;
        }
        retryRound = 0;
    }
#ifdef CREW_DEV
#include "search/independent-retry.inl"
#endif
}
if ((!segment.triedPortal && !(standaloneTrial && found)) || fallbackToNative)
{
    found = runGraph(controls);
}
segment.acceptedPortal = segment.triedPortal && !fallbackToNative;
