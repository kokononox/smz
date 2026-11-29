using System.Runtime.CompilerServices;
using Ams.UI.Models;
using Ams.UI.Services;

internal static class DualLightCalibrationContract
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
        static bool Near(double actual, double expected) => Math.Abs(actual - expected) < 1e-9;

        var suggestion = DualLightCalibration.Suggest(new[]
        {
            (10.0, 20.0), (10.2, 20.2), (9.8, 19.9), (10.1, 20.2), (10.0, 20.1),
        });
        Check(Near(suggestion.MeanCenterLux, 15.05)
              && Near(suggestion.DifferenceCenterLux, 10.1)
              && Near(suggestion.Sensor1CenterLux, 10.0)
              && Near(suggestion.Sensor1MinimumLux, 9.8)
              && Near(suggestion.Sensor1MaximumLux, 10.2)
              && Near(suggestion.Sensor2CenterLux, 20.1)
              && Near(suggestion.Sensor2MinimumLux, 19.9)
              && Near(suggestion.Sensor2MaximumLux, 20.2)
              && suggestion.SampleCount == 5,
            "paired proposal stores raw L1/L2 ranges and the synchronized M/Δ signature");
        Check(suggestion.MeanToleranceLux >= suggestion.MeanMinimumToleranceLux
              && suggestion.DifferenceToleranceLux >= suggestion.DifferenceMinimumToleranceLux
              && suggestion.MeanToleranceLux >= DualLightCalibration.MinimumAxisToleranceLux
              && suggestion.DifferenceToleranceLux >= DualLightCalibration.MinimumAxisToleranceLux
              && LightStateProfile.IsValidDualAxisTolerance(
                  suggestion.MeanToleranceLux, LightStateProfile.MeanLuxToleranceUnitsPerLux)
              && LightStateProfile.IsValidDualAxisTolerance(
                  suggestion.DifferenceToleranceLux,
                  LightStateProfile.DifferenceLuxToleranceUnitsPerLux),
            "automatic tolerance proposals respect robust spread, the 2-Lux floor and board precision");
        var outlierSuggestion = DualLightCalibration.Suggest(
            Enumerable.Range(0, 8).Select(_ => (10.0, 20.0))
                .Append((50.0, 60.0)));
        Check(Near(outlierSuggestion.MeanCenterLux, 15)
              && Near(outlierSuggestion.DifferenceCenterLux, 10)
              && Near(outlierSuggestion.MeanToleranceLux, 2)
              && Near(outlierSuggestion.DifferenceToleranceLux, 2),
            "median/MAD proposals resist a single transient calibration outlier");

        var adjustable = Profile("adjustable", mean: 30, difference: 5, tolerance: 3);
        adjustable.MeanLuxTolerance = 4.25;
        adjustable.DifferenceLuxTolerance = 3.7;
        Check(adjustable.HasValidDualAxisTolerances,
            "independent M and Δ tolerances accept supported board precision at or above 2 Lux");
        adjustable.MeanLuxTolerance = 1.95;
        Check(!adjustable.HasValidDualAxisTolerances,
            "paired tolerance validation rejects values below 2 Lux");
        adjustable.MeanLuxTolerance = 4.25;
        adjustable.DifferenceLuxTolerance = 3.73;
        Check(!adjustable.HasValidDualAxisTolerances,
            "paired tolerance validation rejects values the board fixed-point format cannot represent");
        try
        {
            DualLightCalibration.Suggest(new[] { (1.0, 2.0), (1.0, 2.0) });
            Check(false, "paired proposal refuses too few samples");
        }
        catch (ArgumentException) { Check(true, "paired proposal refuses too few samples"); }

        var first = Profile("first", mean: 20, difference: 0, tolerance: 3);
        var contrastSeparated = Profile("contrast", mean: 20, difference: 10, tolerance: 3);
        var safe = DualLightCalibration.Validate(new[] { first, contrastSeparated });
        Check(safe.IsValid,
            "overlap on mean alone is accepted when contrast gives the required combined-space clearance");

        var tooClose = Profile("too-close", mean: 20, difference: 6.9, tolerance: 3);
        Check(!DualLightCalibration.Validate(new[] { first, tooClose }).IsValid,
            "per-profile tolerances plus the extra inter-profile margin reject insufficient clearance");
        var spreadSuggestion = DualLightCalibration.Suggest(new[]
        {
            (10.0, 20.0), (10.0, 21.0), (10.0, 19.0), (10.0, 22.0),
            (10.0, 18.0), (10.0, 21.0), (10.0, 19.0),
        });
        var autoCandidate = Profile("auto-fit", mean: 20, difference: 7.5, tolerance: 3);
        Check(DualLightCalibration.TryFitAutomaticTolerances(autoCandidate,
                  new[] { first }, spreadSuggestion, out var fittedValidation, out var reduced)
              && reduced && fittedValidation.IsValid
              && autoCandidate.DifferenceLuxTolerance
                 >= spreadSuggestion.DifferenceMinimumToleranceLux
              && autoCandidate.DifferenceLuxTolerance
                 < spreadSuggestion.DifferenceToleranceLux
              && Math.Abs(autoCandidate.DifferenceLuxTolerance
                          * LightStateProfile.DifferenceLuxToleranceUnitsPerLux
                          - Math.Round(autoCandidate.DifferenceLuxTolerance
                                       * LightStateProfile.DifferenceLuxToleranceUnitsPerLux)) < 1e-9,
            "automatic fitting reduces tolerance to the widest safe supported value without going below sample spread");
        var impossibleCandidate = Profile("auto-impossible", mean: 20, difference: 6.9, tolerance: 3);
        var tightSuggestion = DualLightCalibration.Suggest(
            Enumerable.Repeat((10.0, 20.0), DualLightCalibration.MinimumSampleCount));
        Check(!DualLightCalibration.TryFitAutomaticTolerances(impossibleCandidate,
                  new[] { first }, tightSuggestion, out _, out _),
            "automatic fitting refuses to violate the one-Lux clearance");
    }

    private static LightStateProfile Profile(string id, double mean, double difference,
        double tolerance)
    {
        var profile = new LightStateProfile
        {
            Id = id,
            Name = id,
            HasDualSensorCalibration = true,
            DualSensorCalibrationRequired = true,
            MeanLuxCenter = mean,
            MeanLuxTolerance = tolerance,
            DifferenceLuxCenter = difference,
            DifferenceLuxTolerance = tolerance,
        };
        return profile;
    }
}
