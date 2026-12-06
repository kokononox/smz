using Ams.UI.Services;

namespace Ams.UI.ViewModels;

public partial class MainViewModel
{
    /// <summary>Project-scoped, user-adjustable ADC cutoff (0..4095).</summary>
    public int PhotocellDisconnectThresholdAdc
    {
        get => _pipelineWorkspace.PhotocellDisconnectThresholdAdc;
        set
        {
            if (!PhotocellDisconnectPolicy.IsValidThreshold(value))
                throw new ArgumentOutOfRangeException(nameof(value), "ADC cutoff must be between 0 and 4095.");
            if (_pipelineWorkspace.PhotocellDisconnectThresholdAdc == value) return;
            _pipelineWorkspace.PhotocellDisconnectThresholdAdc = value;
            OnPropertyChanged();
#if PHOTOCELL_EXPERIMENT
            NotifyPhotocellThresholdPreviewChanged();
#endif
            MarkDirty();
        }
    }

#if PHOTOCELL_EXPERIMENT
    public string PhotocellPresencePreview1 => PreviewPhotocellPresence(
        PhotocellStatusDisplay, PhotocellAdcDisplay, PhotocellAgeDisplay);
    public string PhotocellPresencePreview2 => PreviewPhotocellPresence(
        Photocell2StatusDisplay, Photocell2AdcDisplay, Photocell2AgeDisplay);
    public string PhotocellPresencePreview3 => PreviewPhotocellPresence(
        Photocell3StatusDisplay, Photocell3AdcDisplay, Photocell3AgeDisplay);

    private string PreviewPhotocellPresence(string sensorStatus, string adcText, string ageText)
    {
        if (!IsLightWatchRunning || !sensorStatus.StartsWith("نمونهٔ زندهٔ ADC", StringComparison.Ordinal))
            return "وضعیت اتصال نامشخص";
        if (!ushort.TryParse(adcText, out var adc)
            || !ageText.EndsWith(" ms", StringComparison.Ordinal)
            || !uint.TryParse(ageText[..^3], out var ageMs)
            || ageMs > 1000)
            return "نمونه نامعتبر یا قدیمی";

        return PhotocellDisconnectPolicy.Evaluate(
            adc, PhotocellDisconnectThresholdAdc, sampleFresh: true) switch
        {
            PhotocellThresholdComparison.AtOrAboveThreshold =>
                $"ADC ≥ {PhotocellDisconnectThresholdAdc}: از حد عبور کرده",
            PhotocellThresholdComparison.BelowThreshold =>
                $"ADC < {PhotocellDisconnectThresholdAdc}: زیر حد · بررسی",
            _ => "وضعیت اتصال نامشخص",
        };
    }

    private void NotifyPhotocellThresholdPreviewChanged()
    {
        OnPropertyChanged(nameof(PhotocellPresencePreview1));
        OnPropertyChanged(nameof(PhotocellPresencePreview2));
        OnPropertyChanged(nameof(PhotocellPresencePreview3));
    }
#endif
}
