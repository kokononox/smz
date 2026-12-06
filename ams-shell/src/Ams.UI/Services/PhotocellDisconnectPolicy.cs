namespace Ams.UI.Services;

/// <summary>Diagnostic interpretation of one fresh raw photocell ADC reading.</summary>
public enum PhotocellConnectionAssessment
{
    Unknown,
    LikelyDisconnected,
    LikelyConnected,
}

/// <summary>
/// Applies the user-tuned ADC cutoff to fresh photocell samples. This is a
/// Studio diagnostic only; it does not itself raise an alarm or stop a macro.
/// </summary>
public static class PhotocellDisconnectPolicy
{
    public const int DefaultThresholdAdc = 40;
    public const int MaximumAdcCount = 4095;

    public static bool IsValidThreshold(int thresholdAdc)
        => thresholdAdc is >= 0 and <= MaximumAdcCount;

    public static PhotocellConnectionAssessment Evaluate(
        int? adcRaw, int thresholdAdc, bool sampleFresh)
    {
        if (!sampleFresh || adcRaw is not int value
            || value is < 0 or > MaximumAdcCount
            || !IsValidThreshold(thresholdAdc))
            return PhotocellConnectionAssessment.Unknown;

        return value >= thresholdAdc
            ? PhotocellConnectionAssessment.LikelyConnected
            : PhotocellConnectionAssessment.LikelyDisconnected;
    }
}
