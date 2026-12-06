using System.IO;
using System.Runtime.CompilerServices;
using System.Text.Json;
using Ams.UI.Models;
using Ams.UI.Services;

internal static class PipelineWorkspaceLightProfileContract
{
    [ModuleInitializer]
    internal static void Execute()
    {
        var passed = 0;
        var failed = 0;
        void Check(bool condition, string name)
        {
            if (condition) { passed++; Console.WriteLine("PASS: " + name); }
            else { failed++; Console.WriteLine("FAIL: " + name); }
        }

        var profiles = LightStateDefaults.CreateInitialProfiles();
        for (var i = 0; i < profiles.Count; i++)
        {
            var profile = profiles[i];
            profile.HasDualSensorCalibration = true;
            profile.DualSensorCalibrationRequired = true;
            profile.MeanLuxCenter = 20.5 + i * 20;
            profile.MeanLuxTolerance = i == 0 ? 4.25 : 3.0;
            profile.DifferenceLuxCenter = 0;
            profile.DifferenceLuxTolerance = i == 0 ? 3.7 : 3.0;
            profile.Sensor1LuxCenter = 10 + i;
            profile.Sensor1LuxMinimum = 9 + i;
            profile.Sensor1LuxMaximum = 11 + i;
            profile.Sensor2LuxCenter = 10 + i;
            profile.Sensor2LuxMinimum = 9 + i;
            profile.Sensor2LuxMaximum = 11 + i;
            profile.DualSensorSampleCount = 5;
        }

        var workspace = new PipelineWorkspace { LightStateProfiles = profiles };
        var json = PipelineWorkspaceSerializer.Serialize(workspace);
        var loaded = PipelineWorkspaceSerializer.Deserialize(json);
        using var projectDocument = JsonDocument.Parse(json);
        var macroBanks = projectDocument.RootElement.GetProperty("macroBanks");
        var nightBankEmpty = macroBanks.GetProperty("Night").EnumerateObject()
            .All(route => route.Value.GetArrayLength() == 0);
        var paired = loaded.LightStateProfiles?.Single(profile => profile.Id == "desktop");
        Check(json.Contains("\"lightStateProfiles\"", StringComparison.Ordinal)
              && json.Contains("\"pipelineVersion\": 16", StringComparison.Ordinal)
              && json.Contains("\"macroBanks\"", StringComparison.Ordinal)
              && nightBankEmpty
              && paired is { HasDualSensorCalibration: true, DualSensorCalibrationRequired: true }
              && paired.MeanLuxCenter == 20.5
              && paired.MeanLuxTolerance == 4.25
              && paired.DifferenceLuxCenter == 0
              && paired.DifferenceLuxTolerance == 3.7
              && paired.Sensor1LuxCenter == 10
              && paired.Sensor1LuxMinimum == 9
              && paired.Sensor1LuxMaximum == 11
              && paired.Sensor2LuxCenter == 10
              && paired.Sensor2LuxMinimum == 9
              && paired.Sensor2LuxMaximum == 11
              && paired.DualSensorSampleCount == 5,
            ".amsj v16 round-trips calibration and keeps the new Night route bank empty");

        const string legacy = "{\"app\":\"AMS\",\"pipelineVersion\":14,\"pipelines\":{\"Desktop\":[]}}";
        var legacyLoaded = PipelineWorkspaceSerializer.Deserialize(legacy);
        Check(legacyLoaded.LightStateProfiles is null,
            "legacy .amsj without project calibration keeps the app-level profile fallback");

        const string earlyPipeline = "{\"App\":\"AMS\",\"Pipelines\":{\"Main\":[]}}";
        var earlyPipelineLoaded = PipelineWorkspaceSerializer.Deserialize(earlyPipeline);
        Check(earlyPipelineLoaded[PipelineKind.Desktop].Steps.Count == 0,
            "early pipeline .amsj imports without an explicit version and with legacy casing");

        const string quotedVersion = "{\"app\":\"AMS\",\"pipelineVersion\":\"14\",\"pipelines\":{\"Desktop\":[]}}";
        var quotedVersionLoaded = PipelineWorkspaceSerializer.Deserialize(quotedVersion);
        Check(quotedVersionLoaded[PipelineKind.Desktop].Steps.Count == 0,
            "legacy pipeline .amsj imports a quoted version number");

        var legacyScriptPath = Path.Combine(Path.GetTempPath(), "legacy-amsj-" + Guid.NewGuid().ToString("N") + ".amsj");
        try
        {
            File.WriteAllText(legacyScriptPath,
                "{\"App\":\"AMS\",\"Version\":\"0.8.2\",\"Steps\":[{\"Type\":\"delay\",\"Props\":{},\"Children\":[]}]} ");
            var imported = DocumentService.Load(legacyScriptPath, out var absentProfiles);
            Check(imported.Count == 1 && imported[0].Type == "delay" && absentProfiles is null,
                "legacy single-script .amsj imports without changing app-level profile fallback");

            DocumentService.Save(legacyScriptPath, imported, profiles);
            var savedJson = File.ReadAllText(legacyScriptPath);
            var reloaded = DocumentService.Load(legacyScriptPath, out var reloadedProfiles);
            var desktop = reloadedProfiles?.Single(profile => profile.Id == "desktop");
            Check(savedJson.Contains("\"lightStateProfiles\"", StringComparison.Ordinal)
                  && reloaded.Count == 1 && desktop is { HasDualSensorCalibration: true, DualSensorCalibrationRequired: true }
                  && desktop.MeanLuxCenter == 20.5 && desktop.DifferenceLuxCenter == 0
                  && desktop.MeanLuxTolerance == 4.25 && desktop.DifferenceLuxTolerance == 3.7
                  && desktop.Sensor1LuxCenter == 10 && desktop.Sensor2LuxCenter == 10
                  && desktop.DualSensorSampleCount == 5,
                "legacy .amsj save/load preserves dual layout flags, M/Δ and sensor summaries");

            var migrated = PipelineWorkspace.FromLegacy(reloaded);
            migrated.LightStateProfiles = reloadedProfiles;
            var migratedRoundTrip = PipelineWorkspaceSerializer.Deserialize(
                PipelineWorkspaceSerializer.Serialize(migrated));
            Check(migratedRoundTrip.LightStateProfiles?.Single(profile => profile.Id == "desktop")
                    is { HasDualSensorCalibration: true, MeanLuxCenter: 20.5 },
                "legacy .amsj with embedded profiles migrates into a pipeline workspace");
        }
        finally
        {
            if (File.Exists(legacyScriptPath)) File.Delete(legacyScriptPath);
        }

        Console.WriteLine($"=== Pipeline light-profile results: {passed} passed, {failed} failed ===");
        if (failed > 0) throw new InvalidOperationException($"Pipeline light-profile contract failed: {failed}");
    }
}
