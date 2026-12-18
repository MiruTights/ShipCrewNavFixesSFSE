/**
 * @brief Attempt reciprocal link repair while preserving the caller's Windows error code.
 *
 * @param context Native mesh assembly context.
 * @param repair Pinned sides and expected replacement face.
 */
void RestoreLinkPreservingError(const void *context, const Repair &repair) noexcept
{
    auto e = GetLastError();
    RestoreLink(context, repair);
    SetLastError(e);
}
