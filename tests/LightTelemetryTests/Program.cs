using Ams.UI.Models;
using Ams.UI.Services;

var passed = 0;
var failed = 0;
void Check(bool condition, string name)
{
    if (condition) { passed++; Console.WriteLine("PASS: " + name); }
    else { failed++; Console.WriteLine("FAIL: " + name); }
}
void Rejects(string reply, string name)
{
    try { LightTelemetryParser.Parse(reply); Check(false, name); }
    catch (LightTelemetryProtocolException) { Check(true, name); }
}

await LightExecutionAuthorizationConcurrencyContract.RunAsync();

var csvRows = new[]
{
    new LightTelemetryCaptureRecord("Desk, \"north\"", new DateTimeOffset(2026, 11, 21, 16, 0, 0, TimeSpan.FromHours(3)),
        12.5, "ok", 4, 35.8, "ok", 8),
    new LightTelemetryCaptureRecord("legacy", new DateTimeOffset(2026, 11, 21, 16, 1, 0, TimeSpan.Zero),
        null, "missing", null, null, "unsupported", null),
};
var csv = LightTelemetryCsvExporter.ToCsv(csvRows);
Check(csv.StartsWith("captured_at_utc,environment,sensor1_lux,sensor1_status,sensor1_age_ms,sensor2_lux,sensor2_status,sensor2_age_ms" + Environment.NewLine, StringComparison.Ordinal),
    "CSV exporter writes a stable header");
Check(csv.Contains("\"2026-11-21T13:00:00.0000000+00:00\",\"Desk, \"\"north\"\"\",12.5,\"ok\",4,35.8,\"ok\",8", StringComparison.Ordinal),
    "CSV exporter converts timestamps to UTC and escapes labeled dual-sensor samples");
Check(csv.Contains(",\"legacy\",,\"missing\",,,\"unsupported\"," + Environment.NewLine, StringComparison.Ordinal),
    "CSV exporter leaves missing legacy readings blank");
var formulaCsv = LightTelemetryCsvExporter.ToCsv(new[]
{
    new LightTelemetryCaptureRecord("=1+1", DateTimeOffset.UnixEpoch, 1, "ok", 0, null, "unsupported", null),
});
Check(formulaCsv.Contains("\"'=1+1\"", StringComparison.Ordinal),
    "CSV exporter neutralizes formula-like environment labels");

var at = new DateTimeOffset(2026, 9, 14, 19, 0, 0, TimeSpan.Zero);
var ok = LightTelemetryParser.Parse("OK|LUX|seq=4294967295|lux=59.2|mode=hires|sensor=ok", at);
Check(ok.IsSuccess && ok.Sequence == uint.MaxValue && ok.Lux == 59.2 && ok.Mode == "hires" && ok.ReceivedAt == at,
    "typed parser accepts valid success and uint wrap boundary");
var low = LightTelemetryParser.Parse("OK|LUX|seq=0|lux=0.0|mode=lowres|sensor=ok");
Check(low.IsSuccess && low.Sequence == 0 && low.Lux == 0 && low.Mode == "lowres",
    "typed parser accepts lowres and zero after sequence wrap");
var native = LightTelemetryParser.Parse("OK|LUX|lux=51.7|sensor=ok|age=40");
Check(native.IsSuccess && native.Lux == 51.7 && native.Sequence is null && native.Mode is null,
    "typed parser accepts Native Pico sample age");
var dual = LightTelemetryParser.Parse(
    "OK|LUX2|lux1=51.7|sensor1=ok|age1=40|sensor2=ok|lux2=204.3|age2=55");
Check(dual.IsSuccess && dual.HasDualSensorData && dual.Lux == 51.7 && dual.Lux2 == 204.3
      && dual.Age1Ms == 40 && dual.Age2Ms == 55 && dual.Sensor2Status == "ok",
    "dual-sensor parser exposes both lux values and sample ages");
var secondaryMissing = LightTelemetryParser.Parse(
    "OK|LUX2|lux1=51.7|sensor1=ok|age1=40|sensor2=missing");
Check(secondaryMissing.IsSuccess && secondaryMissing.HasDualSensorData
      && secondaryMissing.Lux == 51.7 && secondaryMissing.Lux2 is null
      && secondaryMissing.Sensor2Status == "missing",
    "dual-sensor parser preserves primary reading when sensor two is missing");
var secondaryWarming = LightTelemetryParser.Parse(
    "OK|LUX2|lux1=51.7|sensor1=ok|age1=40|sensor2=warming");
Check(secondaryWarming.HasDualSensorData && secondaryWarming.Lux2 is null
      && secondaryWarming.Sensor2Status == "warming",
    "dual-sensor parser reports a warming secondary sensor");
var photocellAt = new DateTimeOffset(2026, 11, 26, 17, 0, 0, TimeSpan.Zero);
var photocell = LightTelemetryParser.ParsePhotocell(
    "OK|PHOTO|adc=2048|mv=1650|age=25", photocellAt);
Check(photocell.IsSuccess && photocell.AdcRaw == 2048
      && photocell.Millivolts == 1650 && photocell.AgeMs == 25
      && photocell.ReceivedAt == photocellAt,
    "photocell parser exposes bounded raw ADC, estimated millivolts, age, and time");
var dualPhotocell = LightTelemetryParser.ParsePhotocell(
    "OK|PHOTO|adc=2048|mv=1650|age=25|adc2=1000|mv2=806|age2=25",
    photocellAt);
Check(dualPhotocell.IsSuccess && dualPhotocell.HasSecondSensorData
      && dualPhotocell.AdcRaw2 == 1000 && dualPhotocell.Millivolts2 == 806
      && dualPhotocell.AgeMs2 == 25,
    "photocell parser reads both ADC telemetry channels");
var triplePhotocell = LightTelemetryParser.ParsePhotocell(
    "OK|PHOTO|adc=2048|mv=1650|age=25|adc2=1000|mv2=806|age2=25|adc3=3000|mv3=2418|age3=25",
    photocellAt);
Check(triplePhotocell.IsSuccess && triplePhotocell.HasSecondSensorData
      && triplePhotocell.HasThirdSensorData && triplePhotocell.AdcRaw3 == 3000
      && triplePhotocell.Millivolts3 == 2418 && triplePhotocell.AgeMs3 == 25,
    "photocell parser reads third ADC telemetry while preserving prior channels");
Check(LightTelemetryParser.ParsePhotocell("ERR|NOSAMPLE|PHOTO").Status
      == PhotocellTelemetryStatus.NoSample,
    "photocell parser preserves a not-yet-ready sample state");
Check(LightTelemetryParser.ParsePhotocell("ERR|COMMAND|unknown=PHOTO?").Status
      == PhotocellTelemetryStatus.Unsupported,
    "photocell parser identifies legacy firmware without PHOTO?");
try
{
    LightTelemetryParser.ParsePhotocell("OK|PHOTO|adc=4096|mv=3300|age=0");
    Check(false, "photocell parser rejects ADC values outside 12-bit range");
}
catch (LightTelemetryProtocolException) { Check(true, "photocell parser rejects ADC values outside 12-bit range"); }
try
{
    LightTelemetryParser.ParsePhotocell("OK|PHOTO|adc=1|mv=3301|age=0");
    Check(false, "photocell parser rejects voltage outside the 3.3 V range");
}
catch (LightTelemetryProtocolException) { Check(true, "photocell parser rejects voltage outside the 3.3 V range"); }
try
{
    LightTelemetryParser.ParsePhotocell(
        "OK|PHOTO|adc=1|mv=1|age=0|adc2=4096|mv2=3300|age2=0");
    Check(false, "photocell parser rejects second ADC values outside 12-bit range");
}
catch (LightTelemetryProtocolException) { Check(true, "photocell parser rejects second ADC values outside 12-bit range"); }
try
{
    LightTelemetryParser.ParsePhotocell(
        "OK|PHOTO|adc=1|mv=1|age=0|adc2=2|mv2=2|age2=0|adc3=4096|mv3=3300|age3=0");
    Check(false, "photocell parser rejects third ADC values outside 12-bit range");
}
catch (LightTelemetryProtocolException) { Check(true, "photocell parser rejects third ADC values outside 12-bit range"); }
Check(LightTelemetryParser.Parse("ERR|NOSENSOR|LUX2|sensor1").HasDualSensorData,
    "dual protocol remains identifiable when primary sensor is missing");
Rejects("OK|LUX2|lux1=NaN|sensor1=ok|age1=40|sensor2=missing",
    "dual-sensor parser rejects non-finite lux");
Rejects("OK|LUX2|lux1=1|sensor1=ok|age1=40|sensor2=ok",
    "dual-sensor parser requires the second lux and age when sensor two is ok");
Check(LightTelemetryParser.Parse("ERR|NOSENSOR|LUX").Status == LightTelemetryStatus.NoSensor,
    "missing sensor maps to typed status");
Check(LightTelemetryParser.Parse("ERR|I2C|LUX").Status == LightTelemetryStatus.I2cError,
    "I2C failure maps to typed status");
Check(LightTelemetryParser.Parse("ERR|BUSY|LUX").Status == LightTelemetryStatus.Busy,
    "Busy maps to typed status");
Rejects("LUX?", "request text cannot be parsed as a reply");
Rejects("OK|LUX|seq=1|lux=NaN|mode=hires|sensor=ok", "NaN is rejected");
Rejects("OK|LUX|seq=1|lux=-1|mode=hires|sensor=ok", "negative lux is rejected");
Rejects("OK|LUX|seq=1|lux=1.0|mode=turbo|sensor=ok", "unknown mode is rejected");
Rejects("OK|LUX|seq=1|lux=1.0|mode=hires|sensor=bad", "invalid sensor marker is rejected");
Rejects("OK|LUX|lux=1.0|sensor=ok|age=-1", "negative Native sample age is rejected");
Rejects("OK|LUX|lux=1.0|sensor=ok|extra=1", "unknown compact telemetry field is rejected");
Rejects("ERR|NOSENSOR|LUX|extra", "typed errors must be exact");
var dump = LightCalibrationDumpParser.Parse(
    "OK|CALDUMP|LIGHT|revision=42|mask=0191|profiles=1:5:25,5:250:290,8:599:620,9:380:400");
Check(dump.Revision == 42 && dump.Mask == 0x0191 && dump.Profiles.Count == 4
      && dump.Profiles[0].CenterLux == 1.5 && dump.Profiles[0].ToleranceLux == 1.0
      && dump.Profiles[2].CenterLux == 60.95 && dump.Profiles[2].ToleranceLux == 1.05
      && dump.Profiles[3].CenterLux == 39.0 && dump.Profiles[3].ToleranceLux == 1.0,
    "light calibration dump parses tenths and partial profile mask");
var importTargets = LightStateDefaults.CreateInitialProfiles();
Check(LightCalibrationDumpParser.Apply(dump, importTargets) == 4
      && importTargets.Single(x => x.Id == "desktop").LuxCenter == 1.5
      && importTargets.Single(x => x.Id == "game").LuxCenter == 27
      && importTargets.Single(x => x.Id == "whisper-repeat").LuxTolerance == 1.05
      && importTargets.Single(x => x.Id == "targeted-repeat").LuxCenter == 39.0
      && importTargets.Single(x => x.Id == "login-or-dc").LuxCenter == 74,
    "board calibration import atomically updates only returned ranges");
try
{
    LightCalibrationDumpParser.Parse(
        "OK|CALDUMP|LIGHT|revision=42|mask=0001|profiles=1:30:20");
    Check(false, "light calibration dump rejects inverted range");
}
catch (LightCalibrationDumpProtocolException)
{
    Check(true, "light calibration dump rejects inverted range");
}
try
{
    LightCalibrationDumpParser.Parse(
        "OK|CALDUMP|LIGHT|revision=42|mask=0003|profiles=1:10:20");
    Check(false, "light calibration dump rejects mismatched mask");
}
catch (LightCalibrationDumpProtocolException)
{
    Check(true, "light calibration dump rejects mismatched mask");
}
Check(LightCalibrationDumpParser.Parse(
        "OK|CALDUMP|LIGHT|revision=0|mask=0000|profiles=none").Profiles.Count == 0,
    "empty board calibration dump is represented explicitly");
var sync = BoardLightSync.Parse("OK|CALSYNC|tolerance=20|revision=42|profiles=80:115:100,116:150:130,290:310:300,390:410:400,490:510:500,590:610:600,690:710:700,790:810:800,890:910:900");
var syncTargets = LightStateDefaults.CreateInitialProfiles();
BoardLightSync.Apply(sync, syncTargets);
var syncFirst = syncTargets.Single(x => x.Id == "desktop");
Check(sync.Tolerance == 20 && syncFirst.LuxCenter == 10 && syncFirst.LuxMin == 8 && syncFirst.LuxMax == 11.5,
    "board sync preserves a measured centre and asymmetric effective bounds");
var syncCommand = BoardLightSync.BuildCommand(syncTargets, 2);
Check(syncCommand.StartsWith("CALSYNC|SET|20|80:115:100,116:150:130,"), "board sync roundtrip preserves exact asymmetric bounds");
syncFirst.LuxTolerance = 3;
Check(syncFirst.LuxMin == 7 && syncFirst.LuxMax == 13, "editing tolerance starts a new symmetric candidate");
try { BoardLightSync.Parse("OK|CALSYNC|tolerance=20|revision=42|profiles=80:115:100"); Check(false, "sync rejects partial snapshots"); }
catch (FormatException) { Check(true, "sync rejects partial snapshots"); }
var dualTargets = LightStateDefaults.CreateInitialProfiles();
for (var i = 0; i < BoardLightSync.Ids.Length; i++)
{
    var profile = dualTargets.Single(item => item.Id == BoardLightSync.Ids[i]);
    profile.HasDualSensorCalibration = true;
    profile.DualSensorCalibrationRequired = true;
    profile.MeanLuxCenter = 20.5 + i * 20;
    profile.MeanLuxTolerance = i == 0 ? 4.25 : 3.0;
    profile.DifferenceLuxCenter = 0;
    profile.DifferenceLuxTolerance = i == 0 ? 3.7 : 3.0;
    profile.Sensor1LuxCenter = 20 + i;
    profile.Sensor1LuxMinimum = 19 + i;
    profile.Sensor1LuxMaximum = 21 + i;
    profile.Sensor2LuxCenter = 20 + i;
    profile.Sensor2LuxMinimum = 19 + i;
    profile.Sensor2LuxMaximum = 21 + i;
    profile.DualSensorSampleCount = 5;
}
var dualCommand = DualBoardLightSync.BuildCommand(dualTargets);
Check(dualCommand.StartsWith("CALSYNC|DUAL|SET|profiles=1:410:85:0:37:150,2:810:60:0:30:150,",
        StringComparison.Ordinal),
    "dual board sync serializes paired centers and default photocell tolerance in profile order");
var partialDualIds = new[] { "desktop", "game" };
var partialDualTargets = dualTargets
    .Where(profile => partialDualIds.Contains(profile.Id, StringComparer.Ordinal))
    .ToList();
var partialDualCommand = DualBoardLightSync.BuildCommand(
    partialDualTargets, partialDualIds);
Check(partialDualCommand
      == "CALSYNC|DUAL|SET|profiles=1:410:85:0:37:150,5:2010:60:0:30:150",
    "dual board sync can send selected calibrated profiles and photocell tolerance sparsely");
var tripleTargets = dualTargets.Select(profile => profile.Copy()).ToList();
tripleTargets[0].PhotocellAdcCenter = 1000;
tripleTargets[0].HasPhotocellCalibration = true;
tripleTargets[0].Photocell2AdcCenter = 1200;
tripleTargets[0].Photocell3AdcCenter = 3000;
tripleTargets[0].Photocell3AdcTolerance = 99;
tripleTargets[0].HasPhotocell3Calibration = true;
var tripleCommand = TriplePhotocellBoardSync.BuildCommand(tripleTargets, "desktop");
Check(tripleCommand
      == "CALSYNC|TRIPLE|SET|profile=1:410:85:0:37:1000:150:1:1200:150:0:3000:99:1",
    "triple sync serializes paired values and three channel calibration states");
var tripleReplies = tripleTargets.Select((profile, index) =>
{
    var id = index + 1;
    return "OK|CALSYNC|TRIPLE|revision=88|profile="
        + $"{id}:1:{(uint)Math.Round(profile.MeanLuxCenter * 20)}:"
        + $"{(uint)Math.Round(profile.MeanLuxTolerance * 20)}:"
        + $"{(int)Math.Round(profile.DifferenceLuxCenter * 10)}:"
        + $"{(uint)Math.Round(profile.DifferenceLuxTolerance * 10)}:"
        + $"{profile.PhotocellAdcCenter}:{profile.PhotocellAdcTolerance}:"
        + $"{(profile.HasPhotocellCalibration ? 1 : 0)}:"
        + $"{profile.Photocell2AdcCenter}:{profile.Photocell2AdcTolerance}:"
        + $"{(profile.HasPhotocell2Calibration ? 1 : 0)}:"
        + $"{profile.Photocell3AdcCenter}:{profile.Photocell3AdcTolerance}:"
        + $"{(profile.HasPhotocell3Calibration ? 1 : 0)}";
}).ToArray();
var tripleSingleSnapshot = TriplePhotocellBoardSync.Parse(tripleReplies[0]);
var tripleSnapshot = TriplePhotocellBoardSync.Combine(tripleReplies.Select(
    TriplePhotocellBoardSync.Parse));
var tripleImportTargets = LightStateDefaults.CreateInitialProfiles();
Check(tripleSingleSnapshot.Revision == 88
      && tripleSingleSnapshot.Profiles.Single().HasDualCalibration
      && tripleSingleSnapshot.Profiles.Single().HasPhotocell3Calibration
      && tripleSnapshot.Profiles.Count == 9
      && TriplePhotocellBoardSync.Matches(
          tripleSnapshot, tripleTargets, new[] { "desktop" })
      && TriplePhotocellBoardSync.Apply(tripleSnapshot, tripleImportTargets) == 9
      && tripleImportTargets.All(profile => profile.TriplePhotocellCalibrationRequired)
      && tripleImportTargets[0].HasPhotocellCalibration
      && tripleImportTargets[0].PhotocellAdcCenter == 1000
      && !tripleImportTargets[0].HasPhotocell2Calibration
      && tripleImportTargets[0].Photocell2AdcCenter == 1200
      && tripleImportTargets[0].HasPhotocell3Calibration
      && tripleImportTargets[0].Photocell3AdcCenter == 3000,
    "triple sync parses coherent snapshots, verifies, and imports all channel centers");
var dualSnapshot = DualBoardLightSync.Parse(
    "OK|CALSYNC|DUAL|revision=73|photocell=1|profiles="
    + string.Join(",", BoardLightSync.Ids.Select((profileId, index) =>
    {
        var profile = dualTargets.Single(item => item.Id == profileId);
        return $"{index + 1}:{(uint)Math.Round(profile.MeanLuxCenter * 20)}:"
            + $"{(uint)Math.Round(profile.MeanLuxTolerance * 20)}:"
            + $"{(int)Math.Round(profile.DifferenceLuxCenter * 10)}:"
            + $"{(uint)Math.Round(profile.DifferenceLuxTolerance * 10)}:"
            + $"{profile.PhotocellAdcCenter}:{profile.PhotocellAdcTolerance}:"
            + $"{(profile.HasPhotocellCalibration ? 1 : 0)}";
    })));
Check(dualSnapshot.Revision == 73 && dualSnapshot.Profiles.Count == 9
      && dualSnapshot.Profiles[0] == new DualBoardLightProfile(1, 410, 85, 0, 37)
      && dualSnapshot.SupportsPhotocell
      && DualBoardLightSync.Matches(dualSnapshot, dualTargets)
      && DualBoardLightSync.Matches(dualSnapshot, partialDualTargets, partialDualIds),
    "dual board sync parses a complete M/D snapshot and verifies the round trip");
var changedUnselectedSnapshot = dualSnapshot with
{
    Profiles = dualSnapshot.Profiles.Select(profile => profile.ProfileId == 2
        ? profile with { MeanCenterHalfTenths = profile.MeanCenterHalfTenths + 10 }
        : profile).ToArray(),
};
Check(DualBoardLightSync.Matches(changedUnselectedSnapshot,
        partialDualTargets, partialDualIds),
    "sparse dual sync verifies requested profiles without requiring other centers to match");
var dualImportTargets = LightStateDefaults.CreateInitialProfiles();
var preservedLegacyLux = dualImportTargets[0].LuxCenter;
dualImportTargets[0].Sensor1LuxCenter = 2;
dualImportTargets[0].Sensor1LuxMinimum = 1;
dualImportTargets[0].Sensor1LuxMaximum = 3;
dualImportTargets[0].Sensor2LuxCenter = 2;
dualImportTargets[0].Sensor2LuxMinimum = 1;
dualImportTargets[0].Sensor2LuxMaximum = 3;
dualImportTargets[0].DualSensorSampleCount = 5;
Check(DualBoardLightSync.Apply(dualSnapshot, dualImportTargets) == 9
      && dualImportTargets[0].HasDualSensorCalibration
      && dualImportTargets[0].DualSensorCalibrationRequired
      && dualImportTargets[0].MeanLuxCenter == 20.5
      && dualImportTargets[0].MeanLuxTolerance == 4.25
      && dualImportTargets[0].DifferenceLuxTolerance == 3.7
      && dualImportTargets[0].LuxCenter == preservedLegacyLux
      && dualImportTargets[0].Sensor1LuxCenter is null
      && dualImportTargets[0].Sensor2LuxMaximum is null
      && dualImportTargets[0].DualSensorSampleCount is null,
    "dual board import atomically applies paired centers and clears unavailable raw summaries");
var sparseDualSnapshot = DualBoardLightSync.Parse(
    "OK|CALSYNC|DUAL|revision=74|photocell=1|profiles=1:410:10:0:5:187:150:1");
var sparseDualTargets = LightStateDefaults.CreateInitialProfiles();
Check(DualBoardLightSync.Apply(sparseDualSnapshot, sparseDualTargets) == 1
      && sparseDualTargets[0].HasDualSensorCalibration
      && sparseDualTargets[0].DualSensorCalibrationRequired
      && sparseDualTargets[0].MeanLuxCenter == 20.5
      && sparseDualTargets[0].HasPhotocellCalibration
      && sparseDualTargets[0].PhotocellAdcCenter == 187
      && sparseDualTargets[0].PhotocellAdcTolerance == 150
      && !sparseDualTargets[1].HasDualSensorCalibration
      && sparseDualTargets[1].DualSensorCalibrationRequired
      && sparseDualTargets[1].MeanLuxCenter == 0
      && sparseDualTargets[1].MeanLuxTolerance == 0
      && sparseDualTargets[1].DifferenceLuxTolerance == 0
      && sparseDualTargets[1].Sensor1LuxCenter is null,
    "sparse dual board import marks absent rows pending instead of inventing calibration");
var singleDualImportSnapshot = DualBoardLightSync.Parse(
    "OK|CALSYNC|DUAL|revision=76|photocell=1|profiles=5:2010:60:25:30:188:175:1");
var singleDualImportTargets = LightStateDefaults.CreateInitialProfiles();
singleDualImportTargets.Single(profile => profile.Id == "desktop").LuxCenter = 88.5;
var desktopBeforeSingleImport = singleDualImportTargets.Single(profile => profile.Id == "desktop").Copy();
Check(DualBoardLightSync.ApplyProfile(singleDualImportSnapshot,
          singleDualImportTargets, "game")
      && singleDualImportTargets.Single(profile => profile.Id == "game").HasDualSensorCalibration
      && singleDualImportTargets.Single(profile => profile.Id == "game").MeanLuxCenter == 100.5
      && singleDualImportTargets.Single(profile => profile.Id == "game").DifferenceLuxCenter == 2.5
      && singleDualImportTargets.Single(profile => profile.Id == "game").HasPhotocellCalibration
      && singleDualImportTargets.Single(profile => profile.Id == "game").PhotocellAdcTolerance == 175
      && singleDualImportTargets.Count(profile => profile.HasDualSensorCalibration) == 1
      && singleDualImportTargets.Single(profile => profile.Id == "desktop").LuxCenter
          == desktopBeforeSingleImport.LuxCenter
      && !singleDualImportTargets.Single(profile => profile.Id == "desktop").HasDualSensorCalibration,
    "one dual board profile imports without completing all nine and preserves other positions");
var missingSingleImportSnapshot = DualBoardLightSync.Parse(
    "OK|CALSYNC|DUAL|revision=77|profiles=none");
var gameBeforeMissingImport = singleDualImportTargets.Single(profile => profile.Id == "game").Copy();
Check(!DualBoardLightSync.ApplyProfile(missingSingleImportSnapshot,
          singleDualImportTargets, "game")
      && singleDualImportTargets.Single(profile => profile.Id == "game").MeanLuxCenter
          == gameBeforeMissingImport.MeanLuxCenter
      && singleDualImportTargets.Single(profile => profile.Id == "desktop").LuxCenter
          == desktopBeforeSingleImport.LuxCenter,
    "missing one-position board calibration leaves every Studio profile unchanged");
var emptyDualSnapshot = DualBoardLightSync.Parse(
    "OK|CALSYNC|DUAL|revision=75|profiles=none");
var emptyDualTargets = LightStateDefaults.CreateInitialProfiles();
Check(DualBoardLightSync.Apply(emptyDualSnapshot, emptyDualTargets) == 0
      && emptyDualTargets.All(profile => !profile.HasDualSensorCalibration
          && profile.DualSensorCalibrationRequired
          && profile.MeanLuxTolerance == 0),
    "empty dual board snapshot leaves every profile awaiting physical calibration");
try
{
    DualBoardLightSync.Parse(
        "OK|CALSYNC|DUAL|revision=73|photocell=1|profiles=1:410:10:0:5:180:150:1,1:810:10:0:5:220:150:1");
    Check(false, "dual sync rejects duplicate profile snapshots");
}
catch (FormatException) { Check(true, "dual sync rejects duplicate profile snapshots"); }
try
{
    DualBoardLightSync.BuildCommand(dualTargets.Select((profile, index) =>
    {
        var copy = profile.Copy();
        if (index == 0) copy.MeanLuxTolerance = 3.03;
        return copy;
    }).ToList());
    Check(false, "dual sync rejects tolerance precision absent from the wire protocol");
}
catch (InvalidOperationException) { Check(true, "dual sync rejects tolerance precision absent from the wire protocol"); }
try
{
    DualBoardLightSync.BuildCommand(dualTargets.Select((profile, index) =>
    {
        var copy = profile.Copy();
        if (index == 0) copy.DifferenceLuxTolerance = 1.9;
        return copy;
    }).ToList());
    Check(false, "dual sync rejects paired tolerances below 2 Lux");
}
catch (InvalidOperationException) { Check(true, "dual sync rejects paired tolerances below 2 Lux"); }
var minimumToleranceProfiles = dualTargets.Select(profile => profile.Copy()).ToList();
minimumToleranceProfiles[0].MeanLuxTolerance = 2.0;
minimumToleranceProfiles[0].DifferenceLuxTolerance = 2.0;
Check(DualBoardLightSync.BuildCommand(minimumToleranceProfiles)
        .StartsWith("CALSYNC|DUAL|SET|profiles=1:410:40:0:20:150",
            StringComparison.Ordinal),
    "dual sync accepts 2 Lux minimum tolerances on both transformed axes");
try
{
    var invalidPhoto = dualTargets.Select(profile => profile.Copy()).ToList();
    invalidPhoto[0].PhotocellAdcTolerance = 4096;
    DualBoardLightSync.BuildCommand(invalidPhoto);
    Check(false, "dual sync rejects photocell tolerance outside raw ADC range");
}
catch (InvalidOperationException)
{
    Check(true, "dual sync rejects photocell tolerance outside raw ADC range");
}
Check(LightWatchService.DefaultIntervalMs == 250,
    "Watch default interval is 250 ms");
Check(new[] { 100, 250, 500 }.All(ms =>
        LightWatchService.GetStaleThreshold(TimeSpan.FromMilliseconds(ms)) == TimeSpan.FromSeconds(2)),
    "stale threshold keeps the two-second floor for fast intervals");
Check(LightWatchService.GetStaleThreshold(TimeSpan.FromMilliseconds(1000)) == TimeSpan.FromSeconds(3),
    "stale threshold grows to three intervals when larger");

var oneRead = new FakeBridge(new[] { "OK|LUX|seq=7|lux=12.5|mode=hires|sensor=ok" });
IBoardBridge oneReadContract = oneRead;
var read = await oneReadContract.ReadLightAsync();
Check(read.Sequence == 7 && oneRead.Commands.SequenceEqual(new[] { "LUX?" }) && oneRead.LastTimeoutSeconds == 2,
    "ReadLightAsync sends exact LUX? through the serialized bridge path");

var watchBridge = new FakeBridge(Enumerable.Range(1, 20)
    .Select(i => $"OK|LUX2|lux1={50 + i}.0|sensor1=ok|age1=5|sensor2=ok|lux2={100 + i}.0|age2=7")) { DelayMs = 45 };
var watch = new LightWatchService(watchBridge);
var samples = new List<LightTelemetrySample>();
watch.SampleReceived += sample => { lock (samples) samples.Add(sample); };
await watch.StartAsync(TimeSpan.FromMilliseconds(100));
try
{
    await watch.StartAsync(TimeSpan.FromMilliseconds(100));
    Check(false, "duplicate Watch start is rejected");
}
catch (InvalidOperationException) { Check(true, "duplicate Watch start is rejected"); }
await Task.Delay(360);
await watch.StopAsync();
var stoppedCalls = watchBridge.Commands.Count;
await Task.Delay(150);
Check(stoppedCalls >= 3 && watchBridge.MaxInFlight == 1,
    "Watch takes repeated samples with exactly one request in flight");
Check(watchBridge.Commands.All(command => command == "LUX2?"),
    "Watch prefers dual-sensor telemetry on capable firmware");
Check(watchBridge.Commands.Count == stoppedCalls && !watch.IsRunning,
    "StopAsync cancels and fully joins the Watch loop");
Check(samples.Count >= 3 && samples.All(s => s.HasDualSensorData && s.Lux2 is not null)
      && samples.Select(s => s.Lux).SequenceEqual(
          Enumerable.Range(1, samples.Count).Select(i => (double?)(50 + i))),
    "Watch publishes ordered paired samples");
Check(stoppedCalls - samples.Count is 0 or 1,
    "cancellation drops at most the final in-flight sample");
await watch.DisposeAsync();

var photocellBridge = new FakeBridge(Enumerable.Range(1, 20)
    .Select(i => $"OK|PHOTO|adc={2000 + i}|mv={1612 + i}|age=5")) { DelayMs = 35 };
var photocellWatch = new PhotocellWatchService(photocellBridge);
var photocellSamples = new List<PhotocellTelemetrySample>();
photocellWatch.SampleReceived += sample => { lock (photocellSamples) photocellSamples.Add(sample); };
await photocellWatch.StartAsync(TimeSpan.FromMilliseconds(100));
await Task.Delay(330);
await photocellWatch.StopAsync();
Check(photocellBridge.Commands.Count >= 3
      && photocellBridge.Commands.All(command => command == "PHOTO?")
      && photocellBridge.MaxInFlight == 1,
    "photocell Watch polls only the read-only PHOTO? command serially");
Check(photocellSamples.Count >= 3
      && photocellSamples.All(sample => sample.IsSuccess && sample.AdcRaw is not null)
      && photocellSamples.Select(sample => sample.AdcRaw)
          .SequenceEqual(Enumerable.Range(1, photocellSamples.Count)
              .Select(i => (ushort?)(2000 + i))),
    "photocell Watch publishes ordered raw ADC samples");
await photocellWatch.DisposeAsync();

var unsupportedPhotocellBridge = new FakeBridge(
    new[] { "ERR|COMMAND|unknown=PHOTO?" }) { DelayMs = 5 };
var unsupportedPhotocellWatch = new PhotocellWatchService(unsupportedPhotocellBridge);
var unsupportedPhotocell = new TaskCompletionSource<PhotocellTelemetrySample>(
    TaskCreationOptions.RunContinuationsAsynchronously);
unsupportedPhotocellWatch.SampleReceived += sample => unsupportedPhotocell.TrySetResult(sample);
await unsupportedPhotocellWatch.StartAsync(TimeSpan.FromMilliseconds(100));
var unsupportedPhotoSample = await unsupportedPhotocell.Task.WaitAsync(TimeSpan.FromSeconds(1));
await unsupportedPhotocellWatch.StopAsync();
Check(unsupportedPhotoSample.Status == PhotocellTelemetryStatus.Unsupported
      && unsupportedPhotocellBridge.Commands.SequenceEqual(new[] { "PHOTO?" }),
    "photocell Watch probes old firmware once and stops cleanly");
await unsupportedPhotocellWatch.DisposeAsync();

var legacyBridge = new FakeBridge(new[]
{
    "ERR|COMMAND|unknown=LUX2?",
    "OK|LUX|lux=12.5|sensor=ok|age=20",
    "OK|LUX|lux=12.6|sensor=ok|age=20",
    "OK|LUX|lux=12.7|sensor=ok|age=20",
}) { DelayMs = 5 };
var legacyWatch = new LightWatchService(legacyBridge);
var legacySamples = new List<LightTelemetrySample>();
legacyWatch.SampleReceived += sample => { lock (legacySamples) legacySamples.Add(sample); };
await legacyWatch.StartAsync(TimeSpan.FromMilliseconds(100));
await Task.Delay(220);
await legacyWatch.StopAsync();
Check(legacyBridge.Commands.Count >= 3
      && legacyBridge.Commands[0] == "LUX2?"
      && legacyBridge.Commands[1] == "LUX?"
      && legacyBridge.Commands.Skip(2).All(command => command == "LUX?"),
    "Watch probes dual telemetry once then caches legacy firmware fallback");
Check(legacySamples.Count >= 2 && legacySamples.All(sample => !sample.HasDualSensorData),
    "legacy firmware still feeds the single-sensor live view");
await legacyWatch.DisposeAsync();

var disconnected = new FakeBridge(Array.Empty<string>()) { Connected = false };
try
{
    await new LightWatchService(disconnected).StartAsync(TimeSpan.FromMilliseconds(250));
    Check(false, "Watch requires a connected bridge");
}
catch (InvalidOperationException) { Check(true, "Watch requires a connected bridge"); }
try
{
    await new LightWatchService(oneRead).StartAsync(TimeSpan.FromMilliseconds(125));
    Check(false, "Watch rejects unsupported intervals");
}
catch (ArgumentOutOfRangeException) { Check(true, "Watch rejects unsupported intervals"); }

Console.WriteLine($"=== Light telemetry results: {passed} passed, {failed} failed ===");
return failed == 0 ? 0 : 1;

sealed class FakeBridge : IBoardBridge
{
    private readonly Queue<string> _replies;
    private int _inFlight;
    public FakeBridge(IEnumerable<string> replies) => _replies = new Queue<string>(replies);
    public List<string> Commands { get; } = new();
    public int DelayMs { get; init; }
    public int MaxInFlight { get; private set; }
    public double? LastTimeoutSeconds { get; private set; }
    public bool Connected { get; init; } = true;
    public event EventHandler<string>? LineReceived { add { } remove { } }
    public event EventHandler<BridgeState>? StateChanged { add { } remove { } }
    public BridgeState State => Connected ? BridgeState.Connected : BridgeState.Disconnected;
    public string? FirmwareVersion => "phase-three-test";
    public string? Port => "FAKE";
    public Task ConnectAsync(string portName, CancellationToken ct = default) => Task.CompletedTask;
    public async Task<string> SendAsync(string command, double? timeoutSeconds = null, CancellationToken ct = default)
    {
        var current = Interlocked.Increment(ref _inFlight);
        MaxInFlight = Math.Max(MaxInFlight, current);
        try
        {
            lock (Commands) Commands.Add(command);
            LastTimeoutSeconds = timeoutSeconds;
            if (DelayMs > 0) await Task.Delay(DelayMs, ct);
            lock (_replies)
                return _replies.Count > 0 ? _replies.Dequeue() : "ERR|BUSY|LUX2";
        }
        finally { Interlocked.Decrement(ref _inFlight); }
    }
    public Task SendAbortAsync() => Task.CompletedTask;
    public Task<string> SendPathAsync(IReadOnlyList<(int X, int Y, int DelayMs)> points, CancellationToken ct = default)
        => Task.FromResult("OK|PATH,0");
    public Task DisconnectAsync(CancellationToken ct = default) => Task.CompletedTask;
    public ValueTask DisposeAsync() => ValueTask.CompletedTask;
}
