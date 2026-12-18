// Record accepted transitions during native smoothing so detours start at the last reachable part of the
// chain.
/**
 * @brief Observe a native smoothing run and retain its reachability result.
 *
 * @param builder Native smoothing graph builder.
 * @param start Native start descriptor.
 * @param end Native endpoint descriptor.
 */
bool HookSmoothRun(void *builder, const void *start, const void *end)
{
    /** @brief Signature of the native smoothing callback. */
    using Fn = bool (*)(void *, const void *, const void *);

    Smoothing::Run graph(builder, g_collectCorridorRetry || DirectRoute::active);
    graph.session.stream.enabled = DirectRoute::active != nullptr;
    graph.session.compact = graph.session.stream.enabled && !g_collectCorridorRetry;
    const bool result = reinterpret_cast<Fn>(g_base + AL::at<134290>)(builder, start, end);
    if (g_collectCorridorRetry)
        graph.Finish(result);
    if (DirectRoute::active && !result)
    {
        auto &reach = *DirectRoute::active;
        auto &stream = graph.session.stream;
        stream.resolve(graph.session, reach);
    }
    return result;
}

/**
 * @brief Record tangent candidates that survive native filtering.
 *
 * @param descriptor Corner geometry passed to the filter.
 * @param direction Candidate travel direction.
 * @param target Target shape descriptor.
 * @param output Native buffer for accepted tangents.
 */
unsigned HookFilteredTangents(const void *descriptor, const void *direction, const void *target, void *output)
{
    Smoothing::Tangent tangent(descriptor, target);
    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, const void *, void *)>(
        g_base + AL::at<134305>)(descriptor, direction, target, output);
    tangent.Finish(result);
    return result;
}

/**
 * @brief Observe the tangent candidates produced before filtering.
 *
 * @param from Source shape descriptor.
 * @param to Target shape descriptor.
 * @param side Requested tangent side.
 * @param output Native buffer for generated tangents.
 */
unsigned HookRawTangents(const void *from, const void *to, unsigned side, void *output)
{

    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, unsigned, void *)>(
        g_base + AL::at<134271>)(from, to, side, output);
    if (result == 1 && Smoothing::Tangent::current)
        Smoothing::Tangent::current->single = true;
    return result;
}

/**
 * @brief Track a forward evaluation and its contribution to reachable progress.
 *
 * @param builder Native smoothing graph builder.
 * @param state Native graph state being evaluated.
 */
float HookSmoothForward(void *builder, const void *state)
{
    Smoothing::Evaluation graph(state);
    ForwardChecks checks;
#ifdef CREW_PROBE
    ArcProbe::Evaluation arc{};
    auto *priorArc = std::exchange(ArcProbe::current, ArcProbe::active ? &arc : nullptr);
#endif
    const auto previous = std::exchange(g_forwardChecks, g_smoothReasons ? &checks : nullptr);
    const float result =
        reinterpret_cast<float (*)(void *, const void *)>(g_base + AL::at<134307>)(builder, state);
    g_forwardChecks = previous;
    graph.Finish(result, checks.mask);
#ifdef CREW_PROBE
    ArcProbe::current = priorArc;
    ArcProbe::finish(arc, state, result, checks.mask);
#endif
    return result;
}
