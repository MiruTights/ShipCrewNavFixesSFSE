void RestoreLinkPreservingError(const void *context, const Repair &repair) noexcept
{
    auto e = GetLastError();
    RestoreLink(context, repair);
    SetLastError(e);
}
