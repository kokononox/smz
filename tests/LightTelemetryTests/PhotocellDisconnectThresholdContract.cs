using System.Runtime.CompilerServices;
using Ams.UI.Models;
using Ams.UI.Services;

internal static class PhotocellDisconnectThresholdContract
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

        var freshBelow = PhotocellDisconnectPolicy.Evaluate(39, 40, sampleFresh: true);
        var freshAtCutoff = PhotocellDisconnectPolicy.Evaluate(40, 40, sampleFresh: true);
        Check(freshBelow == PhotocellThresholdComparison.BelowThreshold,
            "fresh ADC below the configured cutoff is reported as below threshold");
        Check(freshAtCutoff == PhotocellThresholdComparison.AtOrAboveThreshold,
            "ADC equal to the cutoff is reported as at-or-above threshold");
        Check(PhotocellDisconnectPolicy.Evaluate(20, 40, sampleFresh: false)
                == PhotocellThresholdComparison.Unknown
              && PhotocellDisconnectPolicy.Evaluate(null, 40, sampleFresh: true)
                == PhotocellThresholdComparison.Unknown,
            "missing or stale samples never claim a connection state");
        Check(PhotocellDisconnectPolicy.Evaluate(4096, 40, sampleFresh: true)
                == PhotocellThresholdComparison.Unknown,
            "out-of-range ADC values are rejected");

        var defaultWorkspace = new PipelineWorkspace();
        var defaultJson = PipelineWorkspaceSerializer.Serialize(defaultWorkspace);
        var defaultLoaded = PipelineWorkspaceSerializer.Deserialize(defaultJson);
        Check(defaultWorkspace.PhotocellDisconnectThresholdAdc == 40
              && defaultLoaded.PhotocellDisconnectThresholdAdc == 40,
            "new projects default to ADC threshold 40 and persist it");

        defaultWorkspace.PhotocellDisconnectThresholdAdc = 1234;
        var customJson = PipelineWorkspaceSerializer.Serialize(defaultWorkspace);
        Check(PipelineWorkspaceSerializer.Deserialize(customJson).PhotocellDisconnectThresholdAdc == 1234,
            "custom ADC threshold round-trips in the project file");

        var oldProject = PipelineWorkspaceSerializer.Deserialize(
            "{\"app\":\"AMS\",\"pipelineVersion\":14,\"pipelines\":{\"Desktop\":[]}}");
        Check(oldProject.PhotocellDisconnectThresholdAdc == 40,
            "older projects without a photocell threshold receive the safe default");

        var invalidRejected = false;
        defaultWorkspace.PhotocellDisconnectThresholdAdc = 4096;
        try { _ = PipelineWorkspaceSerializer.Serialize(defaultWorkspace); }
        catch (InvalidDataException) { invalidRejected = true; }
        Check(invalidRejected, "project serialization rejects ADC cutoffs outside 0..4095");

        Console.WriteLine($"=== Photocell threshold results: {passed} passed, {failed} failed ===");
        if (failed > 0)
            throw new InvalidOperationException($"Photocell threshold contract failed: {failed}");
    }
}
