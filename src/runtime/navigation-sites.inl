// Address Library locations and byte signatures for the supported executable. Check both the call site and
// its target before patching.
constexpr AL::Location kSetup = AL::at<103441>;
constexpr AL::Location kInstall = AL::at<134935>;
constexpr std::size_t kDetailedPointStride = CrewABI::profile.StridePathPoint;
constexpr AL::Location kEdgeWidthCompare = AL::Sites::EdgeWidth;
constexpr std::array<std::uint8_t, 8> kOriginalWidthCompare{
    0xC5, 0xD2, 0x59, 0xCD, // vmulss xmm1, xmm5, xmm5
    0xC5, 0xF8, 0x2F, 0xE1  // vcomiss xmm4, xmm1
};
// The resolver separately verifies the branch destination.
constexpr std::array<std::uint8_t, 7> kWidthCompareContinuation{0x0F, 0x93, 0xC0, 0x84, 0xC0, 0x0F, 0x84};
constexpr std::array<std::uint8_t, 8> kClampStandardWidth{
    0xC5, 0xF2, 0x5D, 0x0D, 0, 0, 0, 0 // vminss xmm1, xmm1, [rip + capSquared]
};
constexpr AL::Location kRequestFilterWidthCompare = AL::Sites::RequestWidth;
constexpr std::array<std::uint8_t, 10> kOriginalRequestFilterCompare{
    0xC4, 0x41, 0x02, 0x59, 0xD7, // vmulss xmm10, xmm15, xmm15
    0xC4, 0xC1, 0x78, 0x2F, 0xC2  // vcomiss xmm0, xmm10
};
// The resolver separately verifies the branch destination.
constexpr std::array<std::uint8_t, 2> kRequestFilterContinuation{0x0F, 0x83};
constexpr std::array<std::uint8_t, 9> kClampRequestFilterWidth{
    0xC4, 0x61, 0x2A, 0x5D, 0x15, 0, 0, 0, 0 // vminss xmm10, xmm10, [rip + capSquared]
};
constexpr AL::Location kSmoothFlaggedCompare = AL::Sites::FlagWidth;
constexpr std::array<std::uint8_t, 9> kSmoothFlaggedCompareBytes{
    0xC4, 0xC1, 0x12, 0x59, 0xCD, // vmulss xmm1, xmm13, xmm13
    0xC5, 0xF8, 0x2F, 0xD1        // vcomiss xmm2, xmm1
};
// The resolver separately verifies the branch destination.
constexpr std::array<std::uint8_t, 2> kSmoothFlaggedContinuation{0x0F, 0x83};
constexpr AL::Location kSmoothFallbackSquare = AL::Sites::FallbackWidth;
constexpr std::array<std::uint8_t, 5> kSmoothFallbackSquareBytes{0xC4, 0x41, 0x12, 0x59,
                                                                 0xF5}; // vmulss xmm14, xmm13, xmm13
constexpr std::array<std::uint8_t, 10> kSmoothFallbackContinuation{0x41, 0x8B, 0xF5, 0x80, 0xBD,
                                                                   0x28, 0x02, 0x00, 0x00, 0x00};
constexpr AL::Location kSmoothFallbackCompareSite = AL::Sites::FallbackCompare;
// The resolver separately verifies the branch destination.
constexpr std::array<std::uint8_t, 7> kSmoothFallbackCompare{0xC4, 0xC1, 0x78, 0x2F, 0xD6, 0x0F, 0x83};
constexpr std::array<std::uint8_t, 9> kClampSmoothFallbackWidth{
    0xC4, 0x61, 0x0A, 0x5D, 0x35, 0, 0, 0, 0 // vminss xmm14, xmm14, [rip + capSquared]
};

/** @brief Relative address of a call and its expected native target. */
struct CallSite
{
    AL::Location at;
    AL::Location original;
};
constexpr CallSite kSetupSite1{AL::Sites::SetupA, kSetup};
constexpr CallSite kSetupSite2{AL::Sites::SetupB, kSetup};
constexpr CallSite kSegmentSite{AL::Sites::Segment, AL::at<134112>};

/**
 * @brief Verify that the call still reaches the expected function.
 *
 * @param site Call site and expected native target.
 */
bool Matches(CallSite site) noexcept;
constexpr CallSite kGraphSite{AL::Sites::Graph, AL::at<134126>};
constexpr CallSite kBadNodeWarningSite{AL::Sites::BadNode, AL::at<134089>};
constexpr CallSite kRequestFilterSite{AL::Sites::Filter, AL::at<135725>};
constexpr CallSite kSmoothSite{AL::Sites::Smooth, AL::at<134127>};
constexpr std::array kInstallSites{CallSite{AL::Sites::InstallPrimary, kInstall},
                                   CallSite{AL::Sites::InstallSecondary, kInstall},
                                   CallSite{AL::Sites::InstallThird, kInstall}};
constexpr std::array<std::uint8_t, 12> kRequestLayout{0x48, 0x8D, 0x4F, 0x18, 0xE8, 0x55,
                                                      0x37, 0xBD, 0x00, 0x88, 0x5F, 0x42};
constexpr std::array<std::uint8_t, 12> kDetailedPointLayout{0x44, 0x8B, 0x89, 0x90, 0x00, 0x00,
                                                            0x00, 0x49, 0x8B, 0xF8, 0xC5, 0x7A};
