/**
 * @file independent-retry.inl
 * @brief Retry a failed graph search with one new exclusion removed from scratch storage.
 */
// A different triangle chain still has to pass the ordinary smoother. Never publish the trial directly to
// the follower.
// After failed constrained searches, vary only the exclusions from pass one.
// The native bad list is never relaxed. Each scratch control owns its input.
if (RetryPolicy::independent && attempt == 2 && layout && !found && segment.firstPassMesh &&
    segment.firstPassEvidence && !outputFaces->size && !outputLinks->size && nativeExclusions->size <= 128 &&
    nativeExclusions->size <= nativeExclusions->capacity && nativeExclusions->data && !segment.preparedSearch &&
    (fallbackToNative || (!portalReady && !standaloneTrial)))
{
    const auto &ev = *segment.firstPassEvidence;
    const auto &witness = *segment.firstPassMesh;
    auto requestStillCurrent = [&] {
        Location confirmedGoal{};
        auto live = CaptureFeedbackMesh(witness.portal);
        uint16_t a = 65535, b = 65535;
        return live && *live == witness.stamp && live->mesh == ev.mesh &&
               pending.request == segment.retryRequest && pending.serial == segment.serial &&
               FindPending(pending.request).serial == pending.serial &&
               pending.task.matches(CurrentTask(pending)) &&
               Read(pending.request + AL::abi.OffsetRequestGoal, confirmedGoal) &&
               RequestIdentity::Same(confirmedGoal, pending.goal) && Ptr(uintptr_t(start) + 16) == live->info &&
               Ptr(uintptr_t(goal) + 16) == live->info && Read(uintptr_t(start) + 32, a) &&
               Read(uintptr_t(goal) + 32, b) && a == ev.first && b == ev.last;
    };
    if (requestStillCurrent() &&
        ev.matches({reinterpret_cast<const TrialInput::Key *>(nativeExclusions->data), nativeExclusions->size}))
    {
        const auto began = GetTickCount64();
        unsigned runs = 0;
        for (unsigned i = ev.before; i < ev.total && runs < 4 && GetTickCount64() - began < 150; ++i)
        {
            const auto &key = ev.saved[i];
            SeamWeld::Triangle t{}, back{};
            if (key.face >= witness.stamp.faceCount || !Read(witness.stamp.faces + sizeof(t) * key.face, t))
                continue;
            unsigned other = t.neighbors[key.side];
            if (other >= witness.stamp.faceCount || !Read(witness.stamp.faces + sizeof(t) * other, back) ||
                ((t.flags | back.flags) & 0x28))
                continue;
            unsigned j = 0;
            while (j < 3 && back.neighbors[j] != key.face)
                ++j;
            if (j == 3)
                continue;
            unsigned reverse = ev.before;
            while (reverse < ev.total && !(ev.saved[reverse].face == other && ev.saved[reverse].side == j))
                ++reverse;
            if (reverse < i)
                continue;
            TrialInput::Trial alternate{};
            auto size = ev.copyWithout(alternate, i, reverse);
            alternate.input = {size, unsigned(alternate.keys.size()), nativeExclusions->arena,
                               uintptr_t(alternate.keys.data())};
            alignas(16) std::array<std::byte, CrewABI::profile.SizeSearchController> tmp{};
            auto addr = uintptr_t(tmp.data());

            /** @brief Native initializer for an independent trial. */
            using Init = void *(*)(void *, uintptr_t, uintptr_t, const void *);
            reinterpret_cast<Init>(g_base + AL::at<135671>)(tmp.data(), pending.request, controlSource,
                                                            &alternate.input);

            /** @brief Owner of the independent search controls. */
            struct Release
            {
                void *ctl;

                /** @brief Release scratch controls even when the alternate search fails. */
                ~Release()
                {
                    reinterpret_cast<void (*)(void *)>(g_base + AL::at<72276>)(ctl);
                }
            } release{tmp.data()};
            std::memcpy(tmp.data() + AL::abi.OffsetSearchControlLimits,
                        reinterpret_cast<const void *>(ctl + AL::abi.OffsetSearchControlLimits), 0x11);
            if (Ptr(addr) != Ptr(ctl) ||
                Ptr(addr + AL::abi.OffsetSearchControlExclusions) != uintptr_t(&alternate.input) ||
                !requestStillCurrent())
                break;
            ++runs;
            segment.preparedSearch.reset();
            bool ok = runGraph(tmp.data());
            CorridorFeedback::Portal neutral{ev.mesh, UINT32_MAX, 0, UINT32_MAX, 0};
            auto reason = TrialInput::check(ok, *outputFaces, *outputLinks, neutral, ev.first, ev.last, ev.total,
                                            nativeExclusions->size);
            if (!reason && outputFaces->size == ev.count)
            {
                unsigned k = 0;
                for (; k < ev.count; ++k)
                {
                    uint16_t id{};
                    if (!Read(outputFaces->data + k * 32 + 8, id) || id != ev.path[k])
                        break;
                }
                if (k == ev.count)
                    reason = "same_chain";
            }
            if (!reason && !requestStillCurrent())
                reason = "stale";
#ifdef CREW_TRACE
            Flight::log(pending.actorID, pending.serial, "INDEPENDENT",
                        "skip=%u:%u other=%u kept=%u count=%u result=%s", unsigned(key.face), key.side, other,
                        size, outputFaces->size, reason ? reason : "accepted");
#endif
            if (!reason)
            {
                found = true;
                fallbackToNative = false;
                standaloneTrial = true;
                segment.triedPortal = false;
                break;
            }
            segment.preparedSearch.reset();
            outputFaces->size = outputLinks->size = 0;
            if (!nativeExclusions->data || nativeExclusions->capacity < ev.total)
                break;
            std::memcpy(reinterpret_cast<void *>(nativeExclusions->data), ev.saved.data(),
                        ev.total * sizeof(TrialInput::Key));
            nativeExclusions->size = ev.total;
        }
    }
}
