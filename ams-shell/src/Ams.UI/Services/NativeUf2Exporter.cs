using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Ams.UI.Models;

namespace Ams.UI.Services;

/// <summary>
/// Compiles the current pipeline workspace to ABP1 and injects it into a fixed-slot
/// native ABVM UF2 template. The operation is entirely local; it does not require
/// Pico SDK, GCC, GitHub, or a network connection.
/// </summary>
public static class NativeUf2Exporter
{
    public sealed record ExportResult(long ProgramBytes, string ProgramSha256, string CompilerSummary,
        string PatcherSummary);

    public static async Task<ExportResult> ExportAsync(string templateUf2, string outputUf2,
        PipelineWorkspace workspace, AppSettings settings,
        CancellationToken cancellationToken = default)
    {
        PipelineWorkspace.EnsureMacroBankExportSupported(workspace);
        if (!File.Exists(templateUf2))
            throw new FileNotFoundException("فایل UF2 پایه پیدا نشد.", templateUf2);
        if (!string.Equals(Path.GetExtension(outputUf2), ".uf2", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("نام فایل خروجی باید پسوند .uf2 داشته باشد.");
        if (!workspace.HumanMouseProfile.IsValid)
            throw new InvalidDataException(
                "Native Export به پروفایل سراسری دست نیاز دارد. ابتدا دکمهٔ "
                + "«ساخت پروفایل دست — ۳۰ ثانیه» را اجرا و پروژه را ذخیره کن.");

        var compiler = FindTool("abvm.py");
        var patcher = FindTool("abvm_uf2.py");
        var staging = Path.Combine(Path.GetTempPath(), "ClassroomStudio-native-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(staging);
        try
        {
            var templateSummary = await RunPythonAsync(patcher,
                ["--inspect", templateUf2], cancellationToken);
            using var templateInfo = JsonDocument.Parse(templateSummary);
            var guardVersionElement = templateInfo.RootElement.GetProperty("guard_descriptor_version");
            int? templateGuardVersion = guardVersionElement.ValueKind == JsonValueKind.Number
                ? guardVersionElement.GetInt32()
                : null;
            var configuredProfiles = workspace.LightStateProfiles
                ?? LightStateProfileStore.Load();
            var profileRequiresTriple = configuredProfiles.Any(profile =>
                profile.TriplePhotocellCalibrationRequired);
            var exportLightTriggers = workspace.NativeLightTriggers;
            if (templateGuardVersion == 11 && exportLightTriggers is null)
                exportLightTriggers = NativeLightTriggerSettings.LegacyEnabled();
            var hasLightTriggerOverrides = exportLightTriggers is not null;
            var triplePhotocell = templateGuardVersion is 9 or 10 or 11 ||
                                  profileRequiresTriple;
            var requiredGuardVersion = hasLightTriggerOverrides ? 11 : 10;
            if (triplePhotocell && templateGuardVersion != requiredGuardVersion)
                throw new InvalidOperationException(
                    "پروژهٔ سه‌فوتوسلی "
                    + (hasLightTriggerOverrides
                        ? "با کلیدهای محرک نوری به فایل پایهٔ runtime سازگار Guard v11"
                        : "برای اجرای حفاظت قطع سنسور به فایل پایهٔ runtime سه‌فوتوسل Guard v10")
                    + " نیاز دارد.");

            var source = Path.Combine(staging, "project.amsj");
            var program = Path.Combine(staging, "program.abp");
            var patched = Path.Combine(staging, "project.uf2");
            var root = JsonNode.Parse(PipelineWorkspaceSerializer.Serialize(workspace))?.AsObject()
                ?? throw new InvalidDataException("ساختار پروژه برای Native Guard معتبر نیست.");
            if(workspace.ShiftSchedule.enabled&&!workspace.Tabs.Any(tab=>ContainsShiftCheck(tab.Steps)))
                throw new InvalidDataException("بررسی ساعت به استپ تأیید شیفت در Desktop و Startup نیاز دارد.");
            if(workspace.Tabs.Any(tab=>ContainsShiftCheck(tab.Steps))) {
                var hashes=ShiftTextValidation.UserHashes(workspace);
                root["nativeShift"]=new JsonObject { ["dayHash"]=hashes.day,["nightHash"]=hashes.night };
            }
            root["nativeGuard"] = BuildNativeGuard(configuredProfiles, triplePhotocell,
                workspace.PhotocellDisconnectThresholdAdc,
                exportLightTriggers);
            root["nativeCycle"] = BuildNativeCycle(settings);
            await File.WriteAllTextAsync(source, root.ToJsonString(
                new System.Text.Json.JsonSerializerOptions { WriteIndented = true }),
                new UTF8Encoding(false), cancellationToken);

            var compilerSummary = await RunPythonAsync(compiler,
                ["compile", source, program, "--routes",
                 "Desktop", "Restart", "Startup", "LoginOrDc", "Dc",
                 "CharacterDashboard", "EnteringGameLoading", "Game", "Targeted", "TargetedRepeat",
                 "Whisper", "WhisperRepeat", "Finish", "SwitchToDay", "SwitchToNight",
                 "Splash"],
                cancellationToken);
            if (!File.Exists(program) || new FileInfo(program).Length == 0)
                throw new InvalidDataException("کامپایلر ABP فایل program.abp را نساخت.");

            var patcherSummary = await RunPythonAsync(patcher,
                [templateUf2, program, patched], cancellationToken);
            if (!File.Exists(patched) || new FileInfo(patched).Length == 0)
                throw new InvalidDataException("Patcher فایل UF2 نهایی را نساخت.");

            var outputDir = Path.GetDirectoryName(Path.GetFullPath(outputUf2));
            if (!string.IsNullOrEmpty(outputDir)) Directory.CreateDirectory(outputDir);
            File.Copy(patched, outputUf2, true);

            var bytes = await File.ReadAllBytesAsync(program, cancellationToken);
            return new ExportResult(bytes.LongLength,
                Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant(),
                compilerSummary, patcherSummary);
        }
        finally
        {
            try { Directory.Delete(staging, true); } catch { }
        }
    }

    private static bool ContainsShiftCheck(IEnumerable<StepNode> nodes)
        => nodes.Any(n=>!n.IsDisabled&&(n.Type=="shiftCheck"||ContainsShiftCheck(n.Children)));

    private static JsonObject BuildNativeGuard(
        IReadOnlyCollection<LightStateProfile> configuredProfiles, bool triplePhotocell,
        int photocellDisconnectThresholdAdc, NativeLightTriggerSettings? lightTriggers)
    {
        var profiles = new JsonArray();
        var dualSensor = triplePhotocell || configuredProfiles.Any(profile =>
            profile.HasDualSensorCalibration || profile.DualSensorCalibrationRequired);
        if (dualSensor)
        {
            if (configuredProfiles.Any(profile => !profile.Enabled || !profile.IsValid))
                throw new InvalidOperationException(
                    "خروجی Native UF2 دوحسگری به پروفایل‌های فعال و معتبر نیاز دارد.");
            var invalidTolerance = configuredProfiles.FirstOrDefault(profile =>
                profile.HasDualSensorCalibration && !profile.HasValidDualAxisTolerances);
            if (invalidTolerance is not null)
                throw new InvalidOperationException(
                    $"تلورانس‌های M و Δ در «{invalidTolerance.Name}» باید دست‌کم "
                    + $"{LightStateProfile.MinimumDualAxisToleranceLux:0.#} لوکس باشند "
                    + "و با گام قابل پشتیبانی برد تنظیم شوند.");
            var separation = DualLightCalibration.Validate(configuredProfiles);
            if (!separation.IsValid)
                throw new InvalidOperationException(DualLightCalibration.DescribeConflicts(separation));
        }
        foreach (var profile in configuredProfiles)
        {
            var nativeProfile = new JsonObject
            {
                ["id"] = profile.Id,
                ["enabled"] = profile.Enabled,
                ["luxCenter"] = profile.LuxCenter,
                ["luxTolerance"] = profile.LuxTolerance,
                ["luxMin"] = profile.LuxMin,
                ["luxMax"] = profile.LuxMax,
                ["stableDurationMs"] = profile.StableDurationMs,
                ["hysteresisLux"] = profile.HysteresisLux,
                ["lightCooldownMs"] = profile.LightCooldownMs,
                ["calibrationCue"] = profile.CalibrationCue,
                ["calibrationCuePattern"] = profile.CalibrationCuePattern,
                ["calibrationCueVolume"] = profile.CalibrationCueVolume,
                ["calibrationCueEnvelope"] = profile.CalibrationCueEnvelope,
                ["calibrationCueTempo"] = profile.CalibrationCueTempo,
            };
            if (dualSensor)
            {
                var pairedCalibration = profile.HasDualSensorCalibration;
                nativeProfile["dualSensorCalibrated"] = pairedCalibration;
                // The uncalibrated values are inert placeholders: v7 Guard
                // descriptors omit those profiles from matching until the
                // physical button calibration records a center on the board.
                // A narrow positive default keeps the descriptor valid without
                // claiming that Studio measured either sensor.
                nativeProfile["meanLuxCenter"] = pairedCalibration
                    ? profile.MeanLuxCenter : profile.LuxCenter;
                nativeProfile["meanLuxTolerance"] = pairedCalibration
                    ? profile.MeanLuxTolerance : DualLightCalibration.MinimumAxisToleranceLux;
                nativeProfile["differenceLuxCenter"] = pairedCalibration
                    ? profile.DifferenceLuxCenter : 0;
                nativeProfile["differenceLuxTolerance"] = pairedCalibration
                    ? profile.DifferenceLuxTolerance : DualLightCalibration.MinimumAxisToleranceLux;
                nativeProfile["photocellAdcCalibrated"] = profile.HasPhotocellCalibration;
                nativeProfile["photocellAdcCenter"] = triplePhotocell
                    ? profile.PhotocellAdcCenter
                    : profile.HasPhotocellCalibration ? profile.PhotocellAdcCenter : 0;
                nativeProfile["photocellAdcTolerance"] = profile.PhotocellAdcTolerance;
                if (triplePhotocell)
                {
                    nativeProfile["photocell2AdcCalibrated"] =
                        profile.HasPhotocell2Calibration;
                    nativeProfile["photocell2AdcCenter"] = profile.Photocell2AdcCenter;
                    nativeProfile["photocell2AdcTolerance"] =
                        profile.Photocell2AdcTolerance;
                    nativeProfile["photocell3AdcCalibrated"] =
                        profile.HasPhotocell3Calibration;
                    nativeProfile["photocell3AdcCenter"] = profile.Photocell3AdcCenter;
                    nativeProfile["photocell3AdcTolerance"] =
                        profile.Photocell3AdcTolerance;
                }
            }
            profiles.Add(nativeProfile);
        }
        var buzzerCues = new JsonArray();
        foreach (var cue in BuzzerSystemCueStore.Load())
        {
            var preset = CalibrationCueCatalog.Get(Math.Max(1, cue.CalibrationCue));
            buzzerCues.Add(new JsonObject
            {
                ["id"] = cue.NumericId,
                ["pattern"] = cue.CalibrationCue == 0 ? cue.CalibrationCuePattern : preset.Pattern,
                ["volume"] = cue.CalibrationCueVolume,
                ["envelope"] = cue.CalibrationCueEnvelope,
                ["tempo"] = cue.CalibrationCueTempo,
            });
        }
        var guard = new JsonObject
        {
            ["enabled"] = true,
            ["sampleMode"] = "hires",
            ["sensorTimeoutMs"] = 1500,
            ["stageWatchdogMinutes"] = 2,
            ["profiles"] = profiles,
            ["buzzerCues"] = buzzerCues,
        };
        if (dualSensor) guard["dualSensor"] = true;
        if (triplePhotocell)
            guard["photocellDisconnectThresholdAdc"] = photocellDisconnectThresholdAdc;
        if (lightTriggers is not null)
        {
            if (!triplePhotocell)
                throw new InvalidOperationException(
                    "کلیدهای مستقل محرک نوری به کالیبراسیون سه‌فوتوسلی نیاز دارند.");
            guard["lightTriggers"] = new JsonObject
            {
                ["targetedNew"] = lightTriggers.TargetedNew,
                ["targetedRepeat"] = lightTriggers.TargetedRepeat,
                ["whisperNew"] = lightTriggers.WhisperNew,
                ["whisperRepeat"] = lightTriggers.WhisperRepeat,
            };
        }
        return guard;
    }

    private static JsonObject BuildNativeCycle(AppSettings settings)
    {
        settings.NormalizeAutoCycleSettings();
        var (restartMin, restartMax) = AppSettings.NormalizeMinuteRange(
            settings.RestartMinMinutes, settings.RestartMaxMinutes, 110, 130);
        return new JsonObject
        {
            ["enabled"] = true,
            ["autoResume"] = settings.AutoResumeEnabled,
            ["runMinSeconds"] = restartMin * 60,
            ["runMaxSeconds"] = restartMax * 60,
            // The initial run is round 1. Four restart/resume transitions create
            // rounds 2..5; the next deadline must start Finish, not a sixth run.
            ["maxRestarts"] = 4,
            // USB can enumerate during BIOS or early Windows boot.  Require a
            // longer continuous-UP settle so Startup runs after the desktop is
            // usable, before the post-restart Guard watchdog is armed.
            ["usbStableMs"] = 30000,
        };
    }

    internal static string FindTool(string name)
    {
        var root = AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar);
        var candidates = new List<string>
        {
            Path.Combine(root, "native-tools", name),
            Path.Combine(root, "tools", name),
        };
        var dir = new DirectoryInfo(root);
        for (var i = 0; i < 6 && dir?.Parent is not null; i++, dir = dir.Parent)
            candidates.Add(Path.Combine(dir.Parent.FullName, "tools", name));
        return PortablePaths.FirstExistingFile(candidates)
            ?? throw new FileNotFoundException($"ابزار Native UF2 پیدا نشد: {name}");
    }

    private static async Task<string> RunPythonAsync(string script, IReadOnlyList<string> arguments,
        CancellationToken cancellationToken)
    {
        var psi = new ProcessStartInfo
        {
            FileName = PortablePaths.FindPython(),
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            UseShellExecute = false,
            CreateNoWindow = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        psi.EnvironmentVariables["PYTHONIOENCODING"] = "utf-8";
        psi.ArgumentList.Add(script);
        foreach (var argument in arguments) psi.ArgumentList.Add(argument);

        using var process = Process.Start(psi)
            ?? throw new InvalidOperationException("اجرای ابزار Native UF2 آغاز نشد.");
        var stdoutTask = process.StandardOutput.ReadToEndAsync(cancellationToken);
        var stderrTask = process.StandardError.ReadToEndAsync(cancellationToken);
        await process.WaitForExitAsync(cancellationToken);
        var stdout = (await stdoutTask).Trim();
        var stderr = (await stderrTask).Trim();
        if (process.ExitCode != 0)
            throw new InvalidOperationException(string.IsNullOrWhiteSpace(stderr)
                ? $"ابزار Native UF2 با کد {process.ExitCode} متوقف شد."
                : stderr);
        return stdout;
    }
}
