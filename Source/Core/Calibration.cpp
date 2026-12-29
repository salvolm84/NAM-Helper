#include "Calibration.h"

#include <cmath>

namespace cal
{
    namespace
    {
        // Peak dBFS for a -10 dBV / 1 kHz sine at hardware gain 0..26 dB (owner's measurement).
        constexpr std::array<double, kNumTableEntries> in1Table {
            -27.0, -26.1, -25.1, -24.1, -23.2, -22.2, -21.3, -20.3, -19.4,
            -18.4, -17.5, -16.6, -15.6, -14.7, -13.8, -12.3, -11.3, -10.3,
             -9.3,  -8.3,  -7.3,  -6.3,  -5.2,  -4.1,  -3.0,  -2.0,  -1.0 };

        constexpr std::array<double, kNumTableEntries> in2Table {
            -27.1, -26.1, -25.1, -24.2, -23.2, -22.3, -21.3, -20.4, -19.4,
            -18.5, -17.5, -16.6, -15.7, -14.8, -13.8, -12.4, -11.3, -10.4,
             -9.4,  -8.3,  -7.3,  -6.3,  -5.2,  -4.1,  -3.0,  -2.0,  -1.0 };

        constexpr std::array<double, kNumTableEntries> emptyTable {};
    }

    double referenceLevelDbu() noexcept
    {
        // dBV -> volts RMS -> dBu
        const double volts = std::pow (10.0, kReferenceLevelDbV / 20.0);
        return 20.0 * std::log10 (volts / kDbuReferenceVolts);
    }

    bool isCalibratedGain (int gainDb) noexcept
    {
        return gainDb >= kMinCalibratedGain && gainDb <= kMaxCalibratedGain;
    }

    const std::array<double, kNumTableEntries>& tableFor (int physicalInput) noexcept
    {
        if (physicalInput == 1) return in1Table;
        if (physicalInput == 2) return in2Table;
        return emptyTable;
    }

    std::optional<double> referencePeakDbfs (int physicalInput, int gainDb) noexcept
    {
        if ((physicalInput != 1 && physicalInput != 2) || ! isCalibratedGain (gainDb))
            return std::nullopt;

        return tableFor (physicalInput)[(size_t) (gainDb - kMinCalibratedGain)];
    }

    std::optional<double> fullScaleDbu (int physicalInput, int gainDb) noexcept
    {
        if (auto p = referencePeakDbfs (physicalInput, gainDb))
            return referenceLevelDbu() - *p;

        return std::nullopt;
    }

    std::optional<double> sendLevelDbu (int measuringPhysicalInput, int measuringGainDb,
                                        double measuredPeakDbfs, double tonePeakDbfs) noexcept
    {
        if (auto c = fullScaleDbu (measuringPhysicalInput, measuringGainDb))
            return *c + measuredPeakDbfs - tonePeakDbfs;

        return std::nullopt;
    }
}
