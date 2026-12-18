// Address Library locations and byte signatures for the supported executable. Check both the call site and
// its target before patching.
constexpr AL::Location kSetup = AL::at<103441>;
constexpr AL::Location kInstall = AL::at<134935>;
constexpr std::size_t kDetailedPointStride = 0x58;
constexpr AL::Location kEdgeWidthCompare = AL::at<72282, 0x183>;
constexpr std::array<std::uint8_t, 8> kOriginalWidthCompare{
    0xC5, 0xD2, 0x59, 0xCD, // vmulss xmm1, xmm5, xmm5
    0xC5, 0xF8, 0x2F, 0xE1  // vcomiss xmm4, xmm1
};
constexpr std::array<std::uint8_t, 11> kWidthCompareContinuation{0x0F, 0x93, 0xC0, 0x84, 0xC0, 0x0F,
                                                                 0x84, 0xFA, 0x02, 0x00, 0x00};
constexpr std::array<std::uint8_t, 8> kClampStandardWidth{
    0xC5, 0xF2, 0x5D, 0x0D, 0, 0, 0, 0 // vminss xmm1, xmm1, [rip + capSquared]
};
constexpr AL::Location kRequestFilterWidthCompare = AL::at<135725, 0x140>;
constexpr std::array<std::uint8_t, 10> kOriginalRequestFilterCompare{
    0xC4, 0x41, 0x02, 0x59, 0xD7, // vmulss xmm10, xmm15, xmm15
    0xC4, 0xC1, 0x78, 0x2F, 0xC2  // vcomiss xmm0, xmm10
};
constexpr std::array<std::uint8_t, 6> kRequestFilterContinuation{
    0x0F, 0x83, 0x94, 0x02, 0x00, 0x00 // jae 2764BB4
};
constexpr std::array<std::uint8_t, 9> kClampRequestFilterWidth{
    0xC4, 0x61, 0x2A, 0x5D, 0x15, 0, 0, 0, 0 // vminss xmm10, xmm10, [rip + capSquared]
};
constexpr AL::Location kSmoothFlaggedCompare = AL::at<134308, 0x1A9>;
constexpr std::array<std::uint8_t, 9> kSmoothFlaggedCompareBytes{
    0xC4, 0xC1, 0x12, 0x59, 0xCD, // vmulss xmm1, xmm13, xmm13
    0xC5, 0xF8, 0x2F, 0xD1        // vcomiss xmm2, xmm1
};
constexpr std::array<std::uint8_t, 6> kSmoothFlaggedContinuation{0x0F, 0x83, 0x90, 0x00, 0x00, 0x00};
constexpr AL::Location kSmoothFallbackSquare = AL::at<134308, 0xF77>;
constexpr std::array<std::uint8_t, 5> kSmoothFallbackSquareBytes{0xC4, 0x41, 0x12, 0x59,
                                                                 0xF5}; // vmulss xmm14, xmm13, xmm13
constexpr std::array<std::uint8_t, 10> kSmoothFallbackContinuation{0x41, 0x8B, 0xF5, 0x80, 0xBD,
                                                                   0x28, 0x02, 0x00, 0x00, 0x00};
constexpr AL::Location kSmoothFallbackCompareSite = AL::at<134308, 0x1069>;
constexpr std::array<std::uint8_t, 11> kSmoothFallbackCompare{
    0xC4, 0xC1, 0x78, 0x2F, 0xD6, 0x0F, 0x83, 0x8D, 0x00, 0x00, 0x00 // vcomiss xmm2, xmm14; jae
};
constexpr std::array<std::uint8_t, 9> kClampSmoothFallbackWidth{
    0xC4, 0x61, 0x0A, 0x5D, 0x35, 0, 0, 0, 0 // vminss xmm14, xmm14, [rip + capSquared]
};

/** @brief Relative address of a call and its expected native target. */
struct CallSite
{
    AL::Location at;
    AL::Location original;
};
constexpr CallSite kSetupSite1{AL::at<103434, 0x13D>, kSetup};
constexpr CallSite kSetupSite2{AL::at<103440, 0x168>, kSetup};
constexpr CallSite kSegmentSite{AL::at<134106, 0xCE>, AL::at<134112>};

/**
 * @brief Verify that the call still reaches the expected function.
 *
 * @param site Call site and expected native target.
 */
bool Matches(CallSite site) noexcept;
constexpr CallSite kGraphSite{AL::at<134119, 0x77D>, AL::at<134126>};
constexpr CallSite kBadNodeWarningSite{AL::at<134119, 0xC57>, AL::at<134089>};
constexpr CallSite kRequestFilterSite{AL::at<134126, 0x517>, AL::at<135725>};
constexpr CallSite kSmoothSite{AL::at<134119, 0xD42>, AL::at<134127>};
constexpr std::array kInstallSites{CallSite{AL::at<134896, 0xA7B>, kInstall},
                                   CallSite{AL::at<134905, 0x70A>, kInstall},
                                   CallSite{AL::at<134909, 0x6C>, kInstall}};
constexpr std::array<std::uint8_t, 12> kRequestLayout{0x48, 0x8D, 0x4F, 0x18, 0xE8, 0x55,
                                                      0x37, 0xBD, 0x00, 0x88, 0x5F, 0x42};
constexpr std::array<std::uint8_t, 12> kDetailedPointLayout{0x44, 0x8B, 0x89, 0x90, 0x00, 0x00,
                                                            0x00, 0x49, 0x8B, 0xF8, 0xC5, 0x7A};
