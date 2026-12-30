using System.Collections.ObjectModel;
using System.Text.Json.Serialization;
using Ams.UI.Services;

namespace Ams.UI.Models;

/// <summary>Fixed workflow tabs used by Classroom Studio and the portable Guard exporter.</summary>
public enum PipelineKind
{
    Desktop,
    Restart,
    Startup,
    LoginOrDc,
    Dc,
    CharacterDashboard,
    EnteringGameLoading,
    Game,
    Targeted,
    TargetedRepeat,
    Whisper,
    Splash,
    WhisperRepeat,
    Finish,
    SwitchToDay,
    SwitchToNight,
    // Resume is intentionally not a UI tab for now; keep the enum name only as a
    // source-compatibility alias for the old exporter.

    // Names kept as value-compatible aliases for the earlier five-tab workspace.
    Launch = Restart,
    Main = Desktop,
    LaunchRecovery = Dc,
    MainRecovery = Dc,
    Resumable = Restart,
    ResumeEssentials = Restart,
}

/// <summary>Operational route bank currently shown in Classroom Studio.</summary>
public enum PipelineMacroBank
{
    Day,
    Night,
}

/// <summary>Game-wide acoustic interrupt configuration.</summary>
public sealed class SoundWatchProfile
{
    public int Id { get; set; }
    public string Name { get; set; } = "";
    public bool Enabled { get; set; }
    /// <summary>Zero means use the calibrated threshold for the lower edge.</summary>
    public int PeakMin { get; set; }
    public int PeakMax { get; set; } = 511;
    public int Priority { get; set; }
    public int MinDurationMs { get; set; } = 60;
    public int ListenWindowMs { get; set; } = 1000;
    public int CooldownMs { get; set; } = 1500;
    /// <summary>
    /// Legacy Build 95-118 per-cast timeout storage. Build 119 migrates these
    /// values into the explicit Catch / Wait For Sound node.
    /// </summary>
    public int TimeoutMinSec { get; set; } = 18;
    public int TimeoutMaxSec { get; set; } = 22;
    public PipelineKind ResponseTab { get; set; }
}

/// <summary>
/// Per-route gates for optical Targeted/Whisper interrupts. New workspaces are
/// default-off; a missing object in an older project means legacy behavior.
/// </summary>
public sealed class NativeLightTriggerSettings
{
    [JsonPropertyName("targetedNew")]
    public bool TargetedNew { get; set; }

    [JsonPropertyName("targetedRepeat")]
    public bool TargetedRepeat { get; set; }

    [JsonPropertyName("whisperNew")]
    public bool WhisperNew { get; set; }

    [JsonPropertyName("whisperRepeat")]
    public bool WhisperRepeat { get; set; }

    public static NativeLightTriggerSettings LegacyEnabled() => new()
    {
        TargetedNew = true,
        TargetedRepeat = true,
        WhisperNew = true,
        WhisperRepeat = true,
    };
}

public sealed class PipelineTabDocument
{
    public PipelineKind Kind { get; init; }
    public string Title { get; init; } = "";
    public string FileName { get; init; } = "";
    public ObservableCollection<StepNode> Steps { get; } = new();
    public bool IsDirty { get; set; }
    public string? ValidationError { get; set; }
}

/// <summary>
/// Owns the workflow tabs. Login/DC remains one optical profile, while DC is a
/// separate executable route selected by GuardTransition whenever the same light is observed
/// after the ordered flow has already entered the game environment.
/// </summary>
public sealed class PipelineWorkspace
{
    // Compatibility contract for older exporters: launch_steps.txt, plan.txt,
    // launch_recovery.txt, main_recovery.txt and resume_essentials.txt remain emitted
    // resumable_steps.txt is still emitted as an empty firmware compatibility file
    // alongside the current desktop/restart/DC route files. PipelineKind.Main is the
    // value-compatible name for Desktop in those documents.
    public const int FormatVersion = 17;
    public ObservableCollection<StepNode> GameBuffs { get; } = new();
    /// <summary>
    /// Optional project-scoped light calibration. Null identifies a legacy .amsj
    /// document which should continue using the app's existing profile defaults.
    /// </summary>
    public List<LightStateProfile>? LightStateProfiles { get; set; }
    /// <summary>
    /// Independent optical interrupt gates. Null preserves legacy Guard routing
    /// for projects created before this option was added.
    /// </summary>
    public NativeLightTriggerSettings? NativeLightTriggers { get; set; } = new();
    /// <summary>ADC cutoff used by photocell disconnect diagnostics; 0..4095.</summary>
    public int PhotocellDisconnectThresholdAdc { get; set; } = 40;
    public int GameMouseFatigueMinutes { get; set; } = 135;
    public ShiftScheduleSettings ShiftSchedule { get; set; } = new();
    public string DayWindowsUser { get; set; } = "";
    public string NightWindowsUser { get; set; } = "";
    public HumanMouseProfile HumanMouseProfile { get; set; } = new();
    public DisplayProfile DisplayProfile { get; set; } = new();
    public ObservableCollection<PipelineTabDocument> Tabs { get; } = new()
    {
        new() { Kind = PipelineKind.Desktop, Title = "Desktop", FileName = "desktop_steps.txt" },
        new() { Kind = PipelineKind.Restart, Title = "After", FileName = "restart_steps.txt" },
        new() { Kind = PipelineKind.Startup, Title = "Startup", FileName = "startup_steps.txt" },
        new() { Kind = PipelineKind.LoginOrDc, Title = "Login / DC", FileName = "login_or_dc_steps.txt" },
        new() { Kind = PipelineKind.Dc, Title = "DC", FileName = "dc_steps.txt" },
        new() { Kind = PipelineKind.CharacterDashboard, Title = "Character Dashboard", FileName = "character_dashboard_steps.txt" },
        new() { Kind = PipelineKind.EnteringGameLoading, Title = "Entering Game / Loading", FileName = "entering_game_loading_steps.txt" },
        new() { Kind = PipelineKind.Game, Title = "Game", FileName = "game_steps.txt" },
        new() { Kind = PipelineKind.Targeted, Title = "Targeted New", FileName = "targeted_steps.txt" },
        new() { Kind = PipelineKind.TargetedRepeat, Title = "Targeted Repeat", FileName = "targeted_repeat_steps.txt" },
        new() { Kind = PipelineKind.Whisper, Title = "Whisper New", FileName = "whisper_steps.txt" },
        new() { Kind = PipelineKind.WhisperRepeat, Title = "Whisper Repeat", FileName = "whisper_repeat_steps.txt" },
        new() { Kind = PipelineKind.Finish, Title = "پایان / Finish", FileName = "finish_steps.txt" },
        new() { Kind = PipelineKind.SwitchToDay, Title = "سوییچ به روز", FileName = "switch_to_day_steps.txt" },
        new() { Kind = PipelineKind.SwitchToNight, Title = "سوییچ به شب", FileName = "switch_to_night_steps.txt" },
        // Compatibility storage only; hidden from PipelineTabs. New catch
        // actions are children of the explicit Game Wait For Sound step.
        new() { Kind = PipelineKind.Splash, Title = "Splash (legacy)", FileName = "splash_steps.txt" },
    };
    /// <summary>
    /// Operational routes for the night shift. Shared routes remain in Tabs and are
    /// intentionally returned by GetTab for either bank.
    /// </summary>
    public ObservableCollection<PipelineTabDocument> NightTabs { get; } = new();

    public List<SoundWatchProfile> SoundProfiles { get; } = new()
    {
        new() { Id = 1, Name = "Whisper", Enabled = false, PeakMin = 0, PeakMax = 511,
            Priority = 10, MinDurationMs = 60, ListenWindowMs = 1000, CooldownMs = 1800,
            ResponseTab = PipelineKind.Whisper },
        new() { Id = 2, Name = "Splash", Enabled = false, PeakMin = 0, PeakMax = 511,
            Priority = 5, MinDurationMs = 60, ListenWindowMs = 1000, CooldownMs = 900,
            ResponseTab = PipelineKind.Splash },
        new() { Id = 3, Name = "Whisper Repeat", Enabled = false, PeakMin = 0, PeakMax = 511,
            Priority = 9, MinDurationMs = 60, ListenWindowMs = 1000, CooldownMs = 1800,
            ResponseTab = PipelineKind.WhisperRepeat },
    };

    public PipelineWorkspace()
    {
        foreach (var tab in Tabs.Where(tab => !IsSharedRoute(tab.Kind)))
            NightTabs.Add(new PipelineTabDocument
            {
                Kind = tab.Kind,
                Title = tab.Title,
                FileName = tab.FileName,
            });
    }

    /// <summary>Routes whose contents are deliberately common to both shifts.</summary>
    public static bool IsSharedRoute(PipelineKind kind)
        => kind is PipelineKind.Startup or PipelineKind.SwitchToDay
            or PipelineKind.SwitchToNight or PipelineKind.Splash;

    public PipelineTabDocument GetTab(PipelineKind kind, PipelineMacroBank bank)
    {
        if (IsSharedRoute(kind) || bank == PipelineMacroBank.Day)
            return Tabs.Single(x => x.Kind == kind);
        return NightTabs.Single(x => x.Kind == kind);
    }

    /// <summary>Route documents in the existing Studio order for the selected bank.</summary>
    public IReadOnlyList<PipelineTabDocument> GetTabsForBank(PipelineMacroBank bank)
        => Tabs.Select(tab => IsSharedRoute(tab.Kind) || bank == PipelineMacroBank.Day
                ? tab
                : NightTabs.Single(nightTab => nightTab.Kind == tab.Kind))
            .ToList();

    /// <summary>All route documents, including both independent operational banks.</summary>
    public IEnumerable<PipelineTabDocument> AllTabs()
        => Tabs.Concat(NightTabs);

    /// <summary>
    /// Export remains disabled until every supported target understands both banks.
    /// Saving and reopening the project is supported in format v16.
    /// </summary>
    public const string MacroBankExportBlockedMessage =
        "این مسیر خروجی فقط یک مجموعه‌ماکرو می‌سازد و بانک مستقل شب را پشتیبانی نمی‌کند؛ برای خروجی اجرایی از Native UF2 استفاده کنید.";

    /// <summary>
    /// Native ABVM export supports v16's complete Day/Night route map. Keep the
    /// check structural so a malformed in-memory workspace can never silently
    /// export only one bank.
    /// </summary>
    public static void EnsureMacroBankExportSupported(PipelineWorkspace? workspace = null)
    {
        if (workspace is null) return;
        var operational = new[]
        {
            PipelineKind.Desktop, PipelineKind.Restart, PipelineKind.LoginOrDc,
            PipelineKind.Dc, PipelineKind.CharacterDashboard,
            PipelineKind.EnteringGameLoading, PipelineKind.Game,
            PipelineKind.Targeted, PipelineKind.TargetedRepeat,
            PipelineKind.Whisper, PipelineKind.WhisperRepeat, PipelineKind.Finish,
        };
        var shared = new[]
        {
            PipelineKind.Startup, PipelineKind.SwitchToDay,
            PipelineKind.SwitchToNight, PipelineKind.Splash,
        };
        foreach (var kind in operational)
        {
            if (workspace.Tabs.Count(tab => tab.Kind == kind) != 1
                || workspace.NightTabs.Count(tab => tab.Kind == kind) != 1)
                throw new InvalidDataException(
                    $"ساختار دو بانک برای مسیر «{PipelineWorkspaceSerializer.CanonicalName(kind)}» کامل نیست.");
        }
        foreach (var kind in shared)
        {
            if (workspace.Tabs.Count(tab => tab.Kind == kind) != 1)
                throw new InvalidDataException(
                    $"مسیر مشترک «{PipelineWorkspaceSerializer.CanonicalName(kind)}» موجود نیست.");
        }
        if (workspace.NightTabs.Any(tab => IsSharedRoute(tab.Kind)
            || !operational.Contains(tab.Kind)))
            throw new InvalidDataException("ساختار بانک Night با قرارداد v16 سازگار نیست.");
    }

    public PipelineTabDocument this[PipelineKind kind] => GetTab(kind, PipelineMacroBank.Day);

    /// <summary>Install the safe default DC popup dismissal when the tab is empty.</summary>
    public void EnsureDcDefaults()
    {
        var dc = this[PipelineKind.Dc];
        if (dc.Steps.Count != 0) return;
        dc.Steps.Add(new StepNode
        {
            Type = "delay",
            Name = "تأخیر تصادفی قبل از بستن Popup DC",
            Props = new Dictionary<string, object?> { ["minMs"] = 88, ["maxMs"] = 188 },
        });
        dc.Steps.Add(new StepNode
        {
            Type = "keyDown",
            Name = "ESC — رد Popup قطع اتصال",
            Props = new Dictionary<string, object?> { ["key"] = "ESC", ["keyboardBoard"] = "default" },
        });
        dc.Steps.Add(new StepNode
        {
            Type = "keyUp",
            Name = "آزادکردن ESC",
            Props = new Dictionary<string, object?> { ["key"] = "ESC", ["keyboardBoard"] = "default" },
        });
        foreach (var node in dc.Steps) node.Parent = null;
    }

    /// <summary>Legacy .amsj files migrate into the requested active tab without losing roots.</summary>
    public static PipelineWorkspace FromLegacy(IEnumerable<StepNode> roots, PipelineKind target = PipelineKind.Desktop)
    {
        var workspace = new PipelineWorkspace();
        workspace.NativeLightTriggers = null;
        // Legacy single-script files never contained a shift schedule. Preserve
        // their prior identity-only behavior while new workspaces default ON.
        workspace.ShiftSchedule.enabled = false;
        foreach (var root in roots)
        {
            DocumentService.FixParents(root, null);
            workspace[target].Steps.Add(root);
        }
        workspace.EnsureDcDefaults();
        return workspace;
    }
}

public sealed class HumanMouseProfile
{
    public int Version { get; set; } = 2;
    public int DurationMs { get; set; }
    public string EncodedSample { get; set; } = "";
    public string CapturedAtUtc { get; set; } = "";
    /// <summary>
    /// Runs a separate, low-duty-cycle humanized mouse actor after a durable
    /// non-Game route completes. It never competes with route actions,
    /// Whisper, calibration, pause, or restart-critical work.
    /// </summary>
    public bool AmbientOutsideGameEnabled { get; set; }
    /// <summary>
    /// Bit zero represents Native Guard profile 1 (Desktop), through bit four
    /// for profile 5 (Game). The safe default covers durable profiles 1..5;
    /// Game continues to use its authored route while it is running.
    /// </summary>
    public int AmbientEnvironmentMask { get; set; } = 0x1f;

    [JsonIgnore]
    public bool IsValid => Version is 1 or 2 && DurationMs >= 30_000
        && HandMovementSample.TryDecode(EncodedSample, out var sample)
        && sample.DurationMs >= 30_000 && sample.Segments.Count >= 20
        && AmbientEnvironmentMask is >= 0 and <= 0xff;
}

/// <summary>
/// Hostless screen geometry used by Native Random Mouse.  Preset is kept for
/// the authoring UI; Width/Height are the authoritative values embedded in
/// ABVM so Custom works without installing Classroom Studio on the target PC.
/// </summary>
public sealed class DisplayProfile
{
    public string Preset { get; set; } = "1920x1080";
    public int Width { get; set; } = 1920;
    public int Height { get; set; } = 1080;
    public bool SoftBoundaryEnabled { get; set; } = true;
    public int SoftMarginPercent { get; set; } = 3;

    [JsonIgnore]
    public bool IsValid => Width is >= 640 and <= 7680
        && Height is >= 480 and <= 4320
        && SoftMarginPercent is >= 1 and <= 20;
}
