using System.Text.Json;
using System.Text.Json.Serialization;
using Ams.UI.Models;

namespace Ams.UI.Services;

/// <summary>Versioned persistence for workflow tabs and project-scoped profiles.</summary>
public static class PipelineWorkspaceSerializer
{
    private sealed class Envelope
    {
        public string app { get; set; } = "AMS";
        public int pipelineVersion { get; set; }
        public Dictionary<string, List<StepNode>> pipelines { get; set; } = new();
        public List<SoundWatchProfile> soundProfiles { get; set; } = new();
        public HumanMouseProfile humanMouseProfile { get; set; } = new();
        public DisplayProfile displayProfile { get; set; } = new();
        public List<StepNode> gameBuffs { get; set; } = new();
        public int gameMouseFatigueMinutes { get; set; } = 135;
        public ShiftScheduleSettings shiftSchedule { get; set; } = new();
        public string dayWindowsUser { get; set; } = "";
        public string nightWindowsUser { get; set; } = "";
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public List<LightStateProfile>? lightStateProfiles { get; set; }
    }

    private static readonly JsonSerializerOptions Options = new()
    {
        WriteIndented = true,
        PropertyNameCaseInsensitive = true,
        AllowTrailingCommas = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
    };

    public static string Serialize(PipelineWorkspace workspace)
    {
        workspace.EnsureDcDefaults();
        workspace.ShiftSchedule.Validate();
        foreach(var tab in workspace.Tabs)ShiftTextValidation.ValidateTree(tab.Steps);
        List<LightStateProfile>? lightProfiles = null;
        if (workspace.LightStateProfiles is not null)
        {
            lightProfiles = workspace.LightStateProfiles.Select(profile => profile.Copy()).ToList();
            if (lightProfiles.Count == 0 || lightProfiles.Any(profile => profile is null || !profile.IsValid)
                || lightProfiles.Select(profile => profile.Id).Distinct(StringComparer.Ordinal).Count() != lightProfiles.Count)
                throw new InvalidDataException("پروفایل‌های نور پروژه خالی، تکراری یا نامعتبرند.");
            lightProfiles = LightStateProfileStore.Normalize(lightProfiles);
            var separation = DualLightCalibration.Validate(lightProfiles);
            if (!separation.IsValid)
                throw new InvalidDataException(DualLightCalibration.DescribeConflicts(separation));
        }
        var envelope = new Envelope
        {
            pipelineVersion = PipelineWorkspace.FormatVersion,
            soundProfiles = workspace.SoundProfiles.Select(CloneSoundProfile).ToList(),
            humanMouseProfile = workspace.HumanMouseProfile,
            displayProfile = workspace.DisplayProfile,
            gameBuffs = workspace.GameBuffs.ToList(),
            gameMouseFatigueMinutes = workspace.GameMouseFatigueMinutes,
            shiftSchedule = workspace.ShiftSchedule,
            dayWindowsUser = (workspace.DayWindowsUser ?? "").Trim(),
            nightWindowsUser = (workspace.NightWindowsUser ?? "").Trim(),
            lightStateProfiles = lightProfiles,
        };
        foreach (var tab in workspace.Tabs)
            envelope.pipelines[CanonicalName(tab.Kind)] = tab.Steps.ToList();
        return JsonSerializer.Serialize(envelope, Options);
    }

    // Enum aliases share values; Enum.ToString() is not a stable persistence contract.
    // Always write the canonical route names requested by the Native exporter.
    public static string CanonicalName(PipelineKind kind) => kind switch
    {
        PipelineKind.Desktop => "Desktop",
        PipelineKind.Restart => "Restart",
        PipelineKind.Startup => "Startup",
        PipelineKind.LoginOrDc => "LoginOrDc",
        PipelineKind.Dc => "Dc",
        PipelineKind.CharacterDashboard => "CharacterDashboard",
        PipelineKind.EnteringGameLoading => "EnteringGameLoading",
        PipelineKind.Game => "Game",
        PipelineKind.Targeted => "Targeted",
        PipelineKind.TargetedRepeat => "TargetedRepeat",
        PipelineKind.Whisper => "Whisper",
        PipelineKind.Splash => "Splash",
        PipelineKind.WhisperRepeat => "WhisperRepeat",
        PipelineKind.Finish => "Finish",
        PipelineKind.SwitchToDay => "SwitchToDay",
        PipelineKind.SwitchToNight => "SwitchToNight",
        _ => throw new ArgumentOutOfRangeException(nameof(kind), kind, "Unknown pipeline route."),
    };

    public static PipelineWorkspace Deserialize(string json)
    {
        using var document = JsonDocument.Parse(json);
        var root = document.RootElement;
        if (root.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException("Not an AMS pipeline document.");
        if (!TryGetPropertyIgnoreCase(root, "app", out var app)
            || app.ValueKind != JsonValueKind.String || app.GetString() != "AMS")
            throw new InvalidDataException("Not an AMS pipeline document.");
        if (!TryGetPropertyIgnoreCase(root, "pipelines", out var pipelines)
            || pipelines.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException("Pipeline document has no pipelines.");

        // The earliest pipeline envelopes did not always write a version field.
        // Their route map is the v1 shape; accept both numeric and quoted versions.
        var version = 1;
        if (TryGetPropertyIgnoreCase(root, "pipelineVersion", out var versionValue))
        {
            if (versionValue.ValueKind == JsonValueKind.Number
                && versionValue.TryGetInt32(out var numericVersion))
                version = numericVersion;
            else if (versionValue.ValueKind == JsonValueKind.String
                && int.TryParse(versionValue.GetString(), out var textVersion))
                version = textVersion;
            else
                throw new InvalidDataException("Invalid AMS pipeline version.");
        }
        if (version is not (1 or 2 or 3 or 4 or 5 or 6 or 7 or 8 or 9 or 10 or 11 or 12 or 13 or 14 or 15))
            throw new InvalidDataException("Unsupported AMS pipeline document.");

        var workspace = new PipelineWorkspace();
        workspace.DayWindowsUser = ReadOptionalUsername(root, "dayWindowsUser");
        if (TryGetPropertyIgnoreCase(root, "lightStateProfiles", out var lightProfilesValue)
            && lightProfilesValue.ValueKind != JsonValueKind.Null)
        {
            if (lightProfilesValue.ValueKind != JsonValueKind.Array)
                throw new InvalidDataException("پروفایل‌های نور داخل پروژه باید یک آرایه باشند.");
            var loadedProfiles = lightProfilesValue.Deserialize<List<LightStateProfile>>()
                ?? throw new InvalidDataException("پروفایل‌های نور پروژه قابل خواندن نیستند.");
            if (loadedProfiles.Count == 0 || loadedProfiles.Any(profile => profile is null || !profile.IsValid)
                || loadedProfiles.Select(profile => profile.Id).Distinct(StringComparer.Ordinal).Count() != loadedProfiles.Count)
                throw new InvalidDataException("پروفایل‌های نور پروژه خالی، تکراری یا نامعتبرند.");
            var normalizedProfiles = LightStateProfileStore.Normalize(loadedProfiles);
            var separation = DualLightCalibration.Validate(normalizedProfiles);
            if (!separation.IsValid)
                throw new InvalidDataException(DualLightCalibration.DescribeConflicts(separation));
            workspace.LightStateProfiles = normalizedProfiles.Select(profile => profile.Copy()).ToList();
        }
        workspace.NightWindowsUser = ReadOptionalUsername(root, "nightWindowsUser");
        if(TryGetPropertyIgnoreCase(root, "shiftSchedule",out var schedule)) {
            if(schedule.ValueKind!=JsonValueKind.Object)
                throw new InvalidDataException("تنظیمات شیفت داخل پروژه نامعتبر است.");
            workspace.ShiftSchedule=schedule.Deserialize<ShiftScheduleSettings>()??new();
            workspace.ShiftSchedule.Validate();
        } else {
            // Older project files did not carry shift-check preferences. Keep
            // those projects identity-only; the new-workspace default is ON.
            workspace.ShiftSchedule.enabled=false;
        }
        if (TryGetPropertyIgnoreCase(root, "gameBuffs", out var buffs)) {
            var list=buffs.Deserialize<List<StepNode>>() ?? new();
            if(list.Count>16)throw new InvalidDataException("حداکثر ۱۶ باف مجاز است.");
            foreach(var buff in list) {
                GameBuffValidation.Validate(buff);
                workspace.GameBuffs.Add(buff);
            }
        }
        if(TryGetPropertyIgnoreCase(root, "gameMouseFatigueMinutes",out var fatigue)) {
            if(!fatigue.TryGetInt32(out var minutes)||minutes<1||minutes>1440)
                throw new InvalidDataException("مدت افت تدریجی سرعت باید ۱ تا ۱۴۴۰ دقیقه باشد.");
            workspace.GameMouseFatigueMinutes=minutes;
        }
        if (version >= 8 && TryGetPropertyIgnoreCase(root, "humanMouseProfile", out var humanProfile)
            && humanProfile.ValueKind == JsonValueKind.Object)
            workspace.HumanMouseProfile =
                humanProfile.Deserialize<HumanMouseProfile>() ?? new();
        if (version >= 9 && TryGetPropertyIgnoreCase(root, "displayProfile", out var displayProfile)
            && displayProfile.ValueKind == JsonValueKind.Object)
        {
            var loaded = displayProfile.Deserialize<DisplayProfile>() ?? new();
            if (!loaded.IsValid)
                throw new InvalidDataException("Display profile dimensions or soft margin are invalid.");
            workspace.DisplayProfile = loaded;
        }
        foreach (var tab in workspace.Tabs) tab.Steps.Clear();
        var hasDc = false;
        foreach (var property in pipelines.EnumerateObject())
        {
            var target = Map(property.Name);
            if (target is null) continue;
            var roots = property.Value.Deserialize<List<StepNode>>() ?? new();
            var tab = workspace[target.Value];
            foreach (var rootNode in roots)
            {
                DocumentService.FixParents(rootNode, null);
                tab.Steps.Add(rootNode);
            }
            if (target == PipelineKind.Dc) hasDc = true;
        }
        if (version >= 4 && TryGetPropertyIgnoreCase(root, "soundProfiles", out var soundProfiles)
            && soundProfiles.ValueKind == JsonValueKind.Array)
        {
            var loaded = soundProfiles.Deserialize<List<SoundWatchProfile>>() ?? new();
            foreach (var source in loaded)
            {
                var target = workspace.SoundProfiles.FirstOrDefault(x => x.Id == source.Id);
                if (target is null || source.ResponseTab is not
                    (PipelineKind.Whisper or PipelineKind.Splash or PipelineKind.WhisperRepeat))
                    continue;
                CopySoundProfile(source, target);
            }
        }
        MigrateExplicitCatchWait(workspace);
        // Build 100 predates the dedicated DC tab. Give it the safe ESC route on import.
        // An explicitly empty DC tab receives the same default so a blank tab never disables
        // popup dismissal by accident.
        if (!hasDc || workspace[PipelineKind.Dc].Steps.Count == 0)
            workspace.EnsureDcDefaults();
        return workspace;
    }

    private static bool TryGetPropertyIgnoreCase(JsonElement element, string propertyName,
        out JsonElement value)
    {
        if (element.ValueKind == JsonValueKind.Object)
        {
            foreach (var property in element.EnumerateObject())
            {
                if (!string.Equals(property.Name, propertyName, StringComparison.OrdinalIgnoreCase))
                    continue;
                value = property.Value;
                return true;
            }
        }
        value = default;
        return false;
    }

    private static string ReadOptionalUsername(JsonElement root, string propertyName)
    {
        if (!TryGetPropertyIgnoreCase(root, propertyName, out var value)
            || value.ValueKind == JsonValueKind.Null)
            return "";
        if (value.ValueKind != JsonValueKind.String)
            throw new InvalidDataException($"'{propertyName}' must be a string.");
        return (value.GetString() ?? "").Trim();
    }

    /// <summary>
    /// Build 119 reverses the Build-95 UI abstraction. Splash is an explicit,
    /// scoped Wait For Sound at the cast site; only Whisper remains global.
    /// The retired Splash tab is copied into the wait node's visible children.
    /// </summary>
    private static void MigrateExplicitCatchWait(PipelineWorkspace workspace)
    {
        var legacyTab = workspace[PipelineKind.Splash];
        var responseSnapshot = StepTreeSerializer.Snapshot(legacyTab.Steps);
        var profile = workspace.SoundProfiles.FirstOrDefault(x => x.Id == 2)
            ?? new SoundWatchProfile
            {
                Id = 2, Name = "Splash", PeakMin = 90, PeakMax = 511,
                MinDurationMs = 60, TimeoutMinSec = 18, TimeoutMaxSec = 22,
                ResponseTab = PipelineKind.Splash,
            };
        var foundCatch = false;
        foreach (var tab in workspace.Tabs.Where(x => x.Kind != PipelineKind.Splash))
            Visit(tab.Steps);
        if (foundCatch) legacyTab.Steps.Clear();
        profile.Enabled = false; // Splash is never part of the global listener.

        void Visit(IEnumerable<StepNode> nodes)
        {
            foreach (var node in nodes)
            {
                var scoped = node.Type == "splashListener"
                    || (node.Type == "waitForSound"
                        && PropEx.GetString(node.Props, "responseRoute", "inline") == "splash");
                if (scoped)
                {
                    foundCatch = true;
                    var wasMarker = node.Type == "splashListener";
                    node.Type = "waitForSound";
                    if (wasMarker)
                    {
                        node.Props = new Dictionary<string, object?>();
                    }
                    SetDefault("title", "Catch / Splash");
                    SetDefault("calibrationId", 2);
                    SetDefault("threshold", Math.Max(1, profile.PeakMin));
                    SetDefault("peakMin", profile.PeakMin);
                    SetDefault("peakMax", profile.PeakMax);
                    SetDefault("soundPriority", profile.Priority);
                    SetDefault("minDurationMs", profile.MinDurationMs);
                    SetDefault("cooldownMs", profile.CooldownMs);
                    SetDefault("timeoutMs", Math.Clamp(
                        PropEx.GetInt(node.Props, "timeoutMaxSec", profile.TimeoutMaxSec), 1, 300) * 1000);
                    SetDefault("responseRoute", "splash");
                    SetDefault("timeoutMinSec", Math.Clamp(profile.TimeoutMinSec, 1, 300));
                    SetDefault("timeoutMaxSec", Math.Clamp(profile.TimeoutMaxSec, 1, 300));
                    SetDefault("timeoutAlarmAfter", 1);
                    SetDefault("onTimeout", "continue");
                    SetDefault("insertIfElse", false);
                    SetDefault("armed", false);
                    if (node.Children.Count == 0 && responseSnapshot.Length > 0)
                        foreach (var child in StepTreeSerializer.Restore(responseSnapshot))
                        {
                            DocumentService.FixParents(child, node);
                            node.Children.Add(child);
                        }

                    void SetDefault(string key, object? value)
                    {
                        if (!node.Props.ContainsKey(key)) node.Props[key] = value;
                    }
                }
                Visit(node.Children);
            }
        }
    }

    private static PipelineKind? Map(string name)
    {
        return name switch
        {
            "Desktop" => PipelineKind.Desktop,
            "SwitchToDay" => PipelineKind.SwitchToDay,
            "SwitchToNight" => PipelineKind.SwitchToNight,
            "Restart" or "After" => PipelineKind.Restart,
            "Startup" => PipelineKind.Startup,
            "LoginOrDc" or "Login" => PipelineKind.LoginOrDc,
            "Dc" or "DC" => PipelineKind.Dc,
            "CharacterDashboard" => PipelineKind.CharacterDashboard,
            "EnteringGameLoading" => PipelineKind.EnteringGameLoading,
            "Game" => PipelineKind.Game,
            "Targeted" => PipelineKind.Targeted,
            "TargetedRepeat" => PipelineKind.TargetedRepeat,
            "Whisper" => PipelineKind.Whisper,
            "WhisperRepeat" => PipelineKind.WhisperRepeat,
            "Finish" or "End" => PipelineKind.Finish,
            "Splash" => PipelineKind.Splash,
            // The Resumable tab was retired; its old data is intentionally ignored.
            "Resumable" => null,
            // v1 five-tab names
            "Launch" => PipelineKind.Restart,
            "Main" => PipelineKind.Desktop,
            "LaunchRecovery" or "MainRecovery" => PipelineKind.Dc,
            "ResumeEssentials" => null,
            _ => null,
        };
    }

    private static SoundWatchProfile CloneSoundProfile(SoundWatchProfile source)
    {
        var clone = new SoundWatchProfile();
        CopySoundProfile(source, clone);
        return clone;
    }

    private static void CopySoundProfile(SoundWatchProfile source, SoundWatchProfile target)
    {
        target.Id = source.Id;
        target.Name = source.Name;
        target.Enabled = source.Enabled;
        target.PeakMin = source.PeakMin;
        target.PeakMax = source.PeakMax;
        target.Priority = source.Priority;
        target.MinDurationMs = source.MinDurationMs;
        target.ListenWindowMs = source.ListenWindowMs;
        target.CooldownMs = source.CooldownMs;
        target.TimeoutMinSec = source.TimeoutMinSec;
        target.TimeoutMaxSec = source.TimeoutMaxSec;
        target.ResponseTab = source.ResponseTab;
    }
}
