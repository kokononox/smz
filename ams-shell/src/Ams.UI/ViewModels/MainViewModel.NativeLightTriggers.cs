using Ams.UI.Models;

namespace Ams.UI.ViewModels;

public partial class MainViewModel
{
    public bool NativeLightTargetedNew
    {
        get => _pipelineWorkspace.NativeLightTriggers?.TargetedNew ?? true;
        set => SetNativeLightTrigger(
            settings => settings.TargetedNew,
            (settings, enabled) => settings.TargetedNew = enabled,
            value, nameof(NativeLightTargetedNew));
    }

    public bool NativeLightTargetedRepeat
    {
        get => _pipelineWorkspace.NativeLightTriggers?.TargetedRepeat ?? true;
        set => SetNativeLightTrigger(
            settings => settings.TargetedRepeat,
            (settings, enabled) => settings.TargetedRepeat = enabled,
            value, nameof(NativeLightTargetedRepeat));
    }

    public bool NativeLightWhisperNew
    {
        get => _pipelineWorkspace.NativeLightTriggers?.WhisperNew ?? true;
        set => SetNativeLightTrigger(
            settings => settings.WhisperNew,
            (settings, enabled) => settings.WhisperNew = enabled,
            value, nameof(NativeLightWhisperNew));
    }

    public bool NativeLightWhisperRepeat
    {
        get => _pipelineWorkspace.NativeLightTriggers?.WhisperRepeat ?? true;
        set => SetNativeLightTrigger(
            settings => settings.WhisperRepeat,
            (settings, enabled) => settings.WhisperRepeat = enabled,
            value, nameof(NativeLightWhisperRepeat));
    }

    private void SetNativeLightTrigger(
        Func<NativeLightTriggerSettings, bool> read,
        Action<NativeLightTriggerSettings, bool> write,
        bool enabled,
        string propertyName)
    {
        var settings = _pipelineWorkspace.NativeLightTriggers;
        if (settings is null)
        {
            // Old projects have no explicit gates. Their current behavior is
            // represented as all-on until the user changes one switch.
            settings = NativeLightTriggerSettings.LegacyEnabled();
            if (read(settings) == enabled) return;
            _pipelineWorkspace.NativeLightTriggers = settings;
        }
        if (read(settings) == enabled) return;
        write(settings, enabled);
        OnPropertyChanged(propertyName);
        MarkDirty();
    }

    private void NotifyNativeLightTriggerBindings()
    {
        OnPropertyChanged(nameof(NativeLightTargetedNew));
        OnPropertyChanged(nameof(NativeLightTargetedRepeat));
        OnPropertyChanged(nameof(NativeLightWhisperNew));
        OnPropertyChanged(nameof(NativeLightWhisperRepeat));
    }
}