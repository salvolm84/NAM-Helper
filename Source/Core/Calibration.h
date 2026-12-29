#pragma once

#include <array>
#include <optional>

/*
    Absolute level calibration for the MOTU UltraLite mk5 front inputs.

    The tables below were measured by the owner with a Ghost Note Audio
    generator set to -10 dBV (1 kHz sine) feeding IN1 / IN2, reading the
    PEAK dBFS level at each hardware gain step 0..26 dB.

        -10 dBV = 0.31623 V RMS  ->  20*log10(0.31623 / 0.7746) = -7.782 dBu

    Full-scale reference ("what dBu RMS sine produces 0 dBFS peak") at gain G:

        C(G) = L_ref - P_ref(G)

    NAM / TONE3000 calibration fields:

        Return Level (dBu)  = output_level_dbu = C_IN1(G_IN1)
        Send Level   (dBu)  = input_level_dbu  = C_IN2(G_IN2) + P_meas - P_send

    where P_send is the digital peak of the test tone played on the send output
    and P_meas is the peak measured on IN2 in loopback.

    Only gains 0..26 dB are calibrated; anything else returns std::nullopt.
*/
namespace cal
{
    constexpr double kDbuReferenceVolts  = 0.7746;   // 0 dBu (NAM convention)
    constexpr double kReferenceLevelDbV  = -10.0;    // Ghost Note setting used for the tables
    constexpr int    kMinCalibratedGain  = 0;
    constexpr int    kMaxCalibratedGain  = 26;
    constexpr int    kNumTableEntries    = kMaxCalibratedGain - kMinCalibratedGain + 1;

    /** Reference generator level in dBu (-10 dBV ~= -7.782 dBu). */
    double referenceLevelDbu() noexcept;

    /** Measured peak dBFS for the -10 dBV reference at a given gain.
        physicalInput: 1 = IN1, 2 = IN2. */
    std::optional<double> referencePeakDbfs (int physicalInput, int gainDb) noexcept;

    /** dBu (RMS, sine) that produces 0 dBFS peak at this input and gain. */
    std::optional<double> fullScaleDbu (int physicalInput, int gainDb) noexcept;

    /** NAM Return Level (output_level_dbu) for the capture input at gain. */
    inline std::optional<double> returnLevelDbu (int physicalInput, int gainDb) noexcept
    {
        return fullScaleDbu (physicalInput, gainDb);
    }

    /** NAM Send Level (input_level_dbu) from a loopback measurement. */
    std::optional<double> sendLevelDbu (int measuringPhysicalInput, int measuringGainDb,
                                        double measuredPeakDbfs, double tonePeakDbfs) noexcept;

    bool isCalibratedGain (int gainDb) noexcept;

    /** Raw tables, exposed for display and tests. Index = gain in dB. */
    const std::array<double, kNumTableEntries>& tableFor (int physicalInput) noexcept;
}
