// Record accepted transitions during native smoothing so detours start at the last reachable part of the
// chain.
bool HookSmoothRun(void *builder, const void *start, const void *end)
{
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
unsigned HookFilteredTangents(const void *descriptor, const void *direction, const void *target, void *output)
{
    Smoothing::Tangent tangent(descriptor, target);
    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, const void *, void *)>(
        g_base + AL::at<134305>)(descriptor, direction, target, output);
    tangent.Finish(result);
    return result;
}
unsigned HookRawTangents(const void *from, const void *to, unsigned side, void *output)
{

    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, unsigned, void *)>(
        g_base + AL::at<134271>)(from, to, side, output);
    if (result == 1 && Smoothing::Tangent::current)
        Smoothing::Tangent::current->single = true;
    return result;
}
float HookSmoothForward(void *builder, const void *state)
{
    Smoothing::Evaluation graph(state);
    ForwardChecks checks;
    const auto previous = std::exchange(g_forwardChecks, g_smoothReasons ? &checks : nullptr);
    const float result =
        reinterpret_cast<float (*)(void *, const void *)>(g_base + AL::at<134307>)(builder, state);
    g_forwardChecks = previous;
    graph.Finish(result, checks.mask);
    return result;
}
