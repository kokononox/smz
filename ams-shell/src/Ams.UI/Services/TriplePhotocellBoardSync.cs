using System.Globalization;
using Ams.UI.Models;

namespace Ams.UI.Services;

public sealed record TriplePhotocellBoardProfile(
    byte ProfileId,
    bool HasDualCalibration,
    uint MeanCenterHalfTenths,
    uint MeanToleranceHalfTenths,
    int DifferenceCenterTenths,
    uint DifferenceToleranceTenths,
    ushort Photocell1Center,
    ushort Photocell1Tolerance,
    bool HasPhotocell1Calibration,
    ushort Photocell2Center,
    ushort Photocell2Tolerance,
    bool HasPhotocell2Calibration,
    ushort Photocell3Center,
    ushort Photocell3Tolerance,
    bool HasPhotocell3Calibration);

public sealed record TriplePhotocellBoardSnapshot(
    uint Revision,
    IReadOnlyList<TriplePhotocellBoardProfile> Profiles);

/// <summary>Strict v9 Guard board synchronization for paired light and three ADC channels.</summary>
public static class TriplePhotocellBoardSync
{
    private const uint MaximumMeanValueHalfTenths = 20_000_000;
    private const int MaximumDifferenceTenths = 10_000_000;
    private static readonly string[] ProfileIds = BoardLightSync.Ids;

    public static TriplePhotocellBoardSnapshot Parse(string reply)
    {
        ArgumentNullException.ThrowIfNull(reply);
        var parts = reply.Trim().Split('|', StringSplitOptions.None);
        if (parts.Length != 5 || parts[0] != "OK" || parts[1] != "CALSYNC"
            || parts[2] != "TRIPLE")
            throw new FormatException("پاسخ همگام‌سازی سه‌فتوسلی نامعتبر است.");

        var revisionText = Field(parts[3], "revision");
        if (!uint.TryParse(revisionText, NumberStyles.None, CultureInfo.InvariantCulture,
                out var revision))
            throw new FormatException("شمارهٔ بازبینی کالیبراسیون نامعتبر است.");

        var encoded = Field(parts[4], "profile").Split(':', StringSplitOptions.None);
        if (encoded.Length != 15
            || !byte.TryParse(encoded[0], NumberStyles.None, CultureInfo.InvariantCulture,
                out var profileId)
            || profileId is < 1 or > 9
            || !TryFlag(encoded[1], out var hasDual)
            || !uint.TryParse(encoded[2], NumberStyles.None, CultureInfo.InvariantCulture,
                out var mean)
            || !uint.TryParse(encoded[3], NumberStyles.None, CultureInfo.InvariantCulture,
                out var meanTolerance)
            || !int.TryParse(encoded[4], NumberStyles.AllowLeadingSign,
                CultureInfo.InvariantCulture, out var difference)
            || !uint.TryParse(encoded[5], NumberStyles.None, CultureInfo.InvariantCulture,
                out var differenceTolerance)
            || !TryChannel(encoded, 6, out var photocell1Center,
                out var photocell1Tolerance, out var photocell1Calibrated)
            || !TryChannel(encoded, 9, out var photocell2Center,
                out var photocell2Tolerance, out var photocell2Calibrated)
            || !TryChannel(encoded, 12, out var photocell3Center,
                out var photocell3Tolerance, out var photocell3Calibrated)
            || mean > MaximumMeanValueHalfTenths
            || meanTolerance is 0 or > MaximumMeanValueHalfTenths
            || difference is < -MaximumDifferenceTenths or > MaximumDifferenceTenths
            || differenceTolerance is 0 or > MaximumDifferenceTenths)
            throw new FormatException("رکورد کالیبراسیون سه‌فتوسلی نامعتبر است.");

        var profile = new TriplePhotocellBoardProfile(profileId, hasDual, mean,
            meanTolerance, difference, differenceTolerance,
            photocell1Center, photocell1Tolerance, photocell1Calibrated,
            photocell2Center, photocell2Tolerance, photocell2Calibrated,
            photocell3Center, photocell3Tolerance, photocell3Calibrated);
        return new TriplePhotocellBoardSnapshot(revision, [profile]);
    }

    public static TriplePhotocellBoardSnapshot Combine(
        IEnumerable<TriplePhotocellBoardSnapshot> snapshots)
    {
        ArgumentNullException.ThrowIfNull(snapshots);
        var items = snapshots.ToArray();
        if (items.Length == 0 || items.Any(item => item is null))
            throw new FormatException("پاسخ‌های پروفایل سه‌فتوسلی خالی هستند.");
        var revision = items[0].Revision;
        var profiles = items.SelectMany(item => item.Profiles).ToArray();
        if (items.Any(item => item.Revision != revision)
            || profiles.Any(profile => profile.ProfileId is < 1 or > 9)
            || profiles.Select(profile => profile.ProfileId).Distinct().Count()
                != profiles.Length)
            throw new FormatException(
                "بازبینی برد حین خواندن تغییر کرده یا شناسهٔ پروفایل تکراری است.");
        return new TriplePhotocellBoardSnapshot(revision,
            profiles.OrderBy(profile => profile.ProfileId).ToArray());
    }

    public static string BuildCommand(IList<LightStateProfile> profiles, string profileId)
    {
        ArgumentNullException.ThrowIfNull(profiles);
        ArgumentException.ThrowIfNullOrWhiteSpace(profileId);
        var index = Array.IndexOf(ProfileIds, profileId);
        if (index < 0)
            throw new InvalidOperationException($"شناسهٔ پروفایل «{profileId}» نامعتبر است.");
        var profile = profiles.SingleOrDefault(candidate => candidate.Id == profileId)
            ?? throw new InvalidOperationException($"پروفایل «{profileId}» پیدا نشد.");
        if (!profile.Enabled || !profile.HasDualSensorCalibration || !profile.IsValid)
            throw new InvalidOperationException(
                $"پروفایل «{profile.Name}» باید فعال و جفت‌کالیبره باشد.");
        if (!profile.HasValidDualAxisTolerances)
            throw new InvalidOperationException(
                $"تلورانس‌های M و Δ در «{profile.Name}» باید دست‌کم "
                + $"{LightStateProfile.MinimumDualAxisToleranceLux:0.#} لوکس باشند "
                + "و با گام قابل پشتیبانی برد تنظیم شوند.");

        var separation = DualLightCalibration.Validate(profiles);
        if (!separation.IsValid)
            throw new InvalidOperationException(DualLightCalibration.DescribeConflicts(separation));

        var mean = ToUnits(profile.MeanLuxCenter, 20, MaximumMeanValueHalfTenths,
            "مرکز میانگین");
        var meanTolerance = ToUnits(profile.MeanLuxTolerance, 20,
            MaximumMeanValueHalfTenths, "تلورانس میانگین", positive: true);
        var difference = ToSignedUnits(profile.DifferenceLuxCenter, 10,
            MaximumDifferenceTenths, "مرکز اختلاف");
        var differenceTolerance = ToUnits(profile.DifferenceLuxTolerance, 10,
            MaximumDifferenceTenths, "تلورانس اختلاف", positive: true);

        var channels = new[]
        {
            (profile.PhotocellAdcCenter, profile.PhotocellAdcTolerance,
                profile.HasPhotocellCalibration, "فتوسل ۱"),
            (profile.Photocell2AdcCenter, profile.Photocell2AdcTolerance,
                profile.HasPhotocell2Calibration, "فتوسل ۲"),
            (profile.Photocell3AdcCenter, profile.Photocell3AdcTolerance,
                profile.HasPhotocell3Calibration, "فتوسل ۳"),
        };
        var fields = new List<string>
        {
            (index + 1).ToString(CultureInfo.InvariantCulture),
            mean.ToString(CultureInfo.InvariantCulture),
            meanTolerance.ToString(CultureInfo.InvariantCulture),
            difference.ToString(CultureInfo.InvariantCulture),
            differenceTolerance.ToString(CultureInfo.InvariantCulture),
        };
        foreach (var (center, tolerance, calibrated, label) in channels)
        {
            if (center is < 0 or > 4095 || tolerance is < 1 or > 4095)
                throw new InvalidOperationException(
                    $"مرکز یا تلورانس {label} در «{profile.Name}» خارج از محدودهٔ ADC است.");
            fields.Add(center.ToString(CultureInfo.InvariantCulture));
            fields.Add(tolerance.ToString(CultureInfo.InvariantCulture));
            fields.Add(calibrated ? "1" : "0");
        }

        return "CALSYNC|TRIPLE|SET|profile=" + string.Join(":", fields);
    }

    public static int Apply(TriplePhotocellBoardSnapshot snapshot,
        IList<LightStateProfile> targets)
    {
        ArgumentNullException.ThrowIfNull(snapshot);
        ArgumentNullException.ThrowIfNull(targets);
        ValidateSnapshot(snapshot);
        var targetById = ProfileIds.ToDictionary(id => id, id =>
            targets.SingleOrDefault(profile => profile.Id == id)
            ?? throw new InvalidOperationException($"پروفایل مقصد «{id}» پیدا نشد."),
            StringComparer.Ordinal);
        var boardById = snapshot.Profiles.ToDictionary(
            profile => ProfileIds[profile.ProfileId - 1], StringComparer.Ordinal);
        var staged = new Dictionary<string, LightStateProfile>(StringComparer.Ordinal);
        foreach (var id in ProfileIds)
        {
            var candidate = targetById[id].Copy();
            candidate.DualSensorCalibrationRequired = true;
            candidate.TriplePhotocellCalibrationRequired = true;
            if (boardById.TryGetValue(id, out var item))
                ApplyBoardProfile(candidate, item);
            else
                ClearBoardCalibration(candidate);
            if (!candidate.IsValid)
                throw new FormatException($"پروفایل «{id}» روی برد معتبر نیست.");
            ClearStudioOnlySamples(candidate);
            staged.Add(id, candidate);
        }

        var separation = DualLightCalibration.Validate(
            staged.Values.Where(profile => profile.HasDualSensorCalibration));
        if (!separation.IsValid)
            throw new InvalidOperationException(
                "پروفایل‌های جفتی روی برد حاشیهٔ جدایی امن ندارند: "
                + DualLightCalibration.DescribeConflicts(separation));
        CopyToTargets(staged, targetById);
        return snapshot.Profiles.Count;
    }

    public static bool ApplyProfile(TriplePhotocellBoardSnapshot snapshot,
        IList<LightStateProfile> targets, string profileId)
    {
        ArgumentNullException.ThrowIfNull(snapshot);
        ArgumentNullException.ThrowIfNull(targets);
        ArgumentException.ThrowIfNullOrWhiteSpace(profileId);
        if (!ProfileIds.Contains(profileId, StringComparer.Ordinal))
            throw new InvalidOperationException($"شناسهٔ پروفایل «{profileId}» نامعتبر است.");
        ValidateSnapshot(snapshot);
        var item = snapshot.Profiles.SingleOrDefault(profile =>
            profile.ProfileId == Array.IndexOf(ProfileIds, profileId) + 1);
        if (item is null)
            return false;

        var target = targets.SingleOrDefault(profile => profile.Id == profileId)
            ?? throw new InvalidOperationException($"پروفایل مقصد «{profileId}» پیدا نشد.");
        var candidate = target.Copy();
        candidate.DualSensorCalibrationRequired = true;
        candidate.TriplePhotocellCalibrationRequired = true;
        ApplyBoardProfile(candidate, item);
        ClearStudioOnlySamples(candidate);
        if (!candidate.IsValid)
            throw new FormatException($"پروفایل «{profileId}» روی برد معتبر نیست.");
        var staged = targets.Select(profile =>
            profile.Id == profileId ? candidate : profile.Copy()).ToArray();
        var separation = DualLightCalibration.Validate(
            staged.Where(profile => profile.HasDualSensorCalibration));
        if (!separation.IsValid)
            throw new InvalidOperationException(
                "پروفایل واردشده با کالیبراسیون‌های جفتی موجود جدایی امن ندارد: "
                + DualLightCalibration.DescribeConflicts(separation));
        CopyProfile(candidate, target);
        return true;
    }

    public static bool Matches(TriplePhotocellBoardSnapshot snapshot,
        IList<LightStateProfile> profiles, IEnumerable<string> profileIds)
    {
        try
        {
            var byId = snapshot.Profiles.ToDictionary(profile => profile.ProfileId);
            foreach (var id in profileIds)
            {
                var numericId = Array.IndexOf(ProfileIds, id) + 1;
                if (numericId <= 0 || !byId.TryGetValue((byte)numericId, out var actual))
                    return false;
                var expected = BuildCommand(profiles, id)["CALSYNC|TRIPLE|SET|profile=".Length..];
                var actualFields = ProfileFields(actual);
                if (!string.Equals(expected, actualFields, StringComparison.Ordinal))
                    return false;
            }
            return true;
        }
        catch
        {
            return false;
        }
    }

    private static string ProfileFields(TriplePhotocellBoardProfile profile)
        => string.Join(":", new[]
        {
            profile.ProfileId.ToString(CultureInfo.InvariantCulture),
            profile.MeanCenterHalfTenths.ToString(CultureInfo.InvariantCulture),
            profile.MeanToleranceHalfTenths.ToString(CultureInfo.InvariantCulture),
            profile.DifferenceCenterTenths.ToString(CultureInfo.InvariantCulture),
            profile.DifferenceToleranceTenths.ToString(CultureInfo.InvariantCulture),
            profile.Photocell1Center.ToString(CultureInfo.InvariantCulture),
            profile.Photocell1Tolerance.ToString(CultureInfo.InvariantCulture),
            profile.HasPhotocell1Calibration ? "1" : "0",
            profile.Photocell2Center.ToString(CultureInfo.InvariantCulture),
            profile.Photocell2Tolerance.ToString(CultureInfo.InvariantCulture),
            profile.HasPhotocell2Calibration ? "1" : "0",
            profile.Photocell3Center.ToString(CultureInfo.InvariantCulture),
            profile.Photocell3Tolerance.ToString(CultureInfo.InvariantCulture),
            profile.HasPhotocell3Calibration ? "1" : "0",
        });

    private static void ValidateSnapshot(TriplePhotocellBoardSnapshot snapshot)
    {
        if (snapshot.Profiles.Count > ProfileIds.Length
            || snapshot.Profiles.Any(profile => profile.ProfileId is < 1 or > 9
                || profile.MeanCenterHalfTenths > MaximumMeanValueHalfTenths
                || profile.MeanToleranceHalfTenths is 0 or > MaximumMeanValueHalfTenths
                || profile.DifferenceCenterTenths is < -MaximumDifferenceTenths
                    or > MaximumDifferenceTenths
                || profile.DifferenceToleranceTenths is 0 or > MaximumDifferenceTenths
                || profile.Photocell1Center > 4095
                || profile.Photocell1Tolerance is 0 or > 4095
                || profile.Photocell2Center > 4095
                || profile.Photocell2Tolerance is 0 or > 4095
                || profile.Photocell3Center > 4095
                || profile.Photocell3Tolerance is 0 or > 4095)
            || snapshot.Profiles.Select(profile => profile.ProfileId).Distinct().Count()
                != snapshot.Profiles.Count)
            throw new FormatException("دادهٔ پروفایل‌های سه‌فتوسلی برد نامعتبر است.");
    }

    private static void ApplyBoardProfile(LightStateProfile target,
        TriplePhotocellBoardProfile item)
    {
        target.HasDualSensorCalibration = item.HasDualCalibration;
        target.MeanLuxCenter = item.HasDualCalibration
            ? item.MeanCenterHalfTenths / 20.0 : 0;
        target.MeanLuxTolerance = item.HasDualCalibration
            ? item.MeanToleranceHalfTenths / 20.0 : 0;
        target.DifferenceLuxCenter = item.HasDualCalibration
            ? item.DifferenceCenterTenths / 10.0 : 0;
        target.DifferenceLuxTolerance = item.HasDualCalibration
            ? item.DifferenceToleranceTenths / 10.0 : 0;
        target.PhotocellAdcCenter = item.Photocell1Center;
        target.PhotocellAdcTolerance = item.Photocell1Tolerance;
        target.HasPhotocellCalibration = item.HasPhotocell1Calibration;
        target.Photocell2AdcCenter = item.Photocell2Center;
        target.Photocell2AdcTolerance = item.Photocell2Tolerance;
        target.HasPhotocell2Calibration = item.HasPhotocell2Calibration;
        target.Photocell3AdcCenter = item.Photocell3Center;
        target.Photocell3AdcTolerance = item.Photocell3Tolerance;
        target.HasPhotocell3Calibration = item.HasPhotocell3Calibration;
    }

    private static void ClearBoardCalibration(LightStateProfile target)
    {
        target.HasDualSensorCalibration = false;
        target.MeanLuxCenter = 0;
        target.MeanLuxTolerance = 0;
        target.DifferenceLuxCenter = 0;
        target.DifferenceLuxTolerance = 0;
        target.HasPhotocellCalibration = false;
        target.PhotocellAdcCenter = 0;
        target.HasPhotocell2Calibration = false;
        target.Photocell2AdcCenter = 0;
        target.HasPhotocell3Calibration = false;
        target.Photocell3AdcCenter = 0;
    }

    private static void ClearStudioOnlySamples(LightStateProfile target)
    {
        target.Sensor1LuxCenter = null;
        target.Sensor1LuxMinimum = null;
        target.Sensor1LuxMaximum = null;
        target.Sensor2LuxCenter = null;
        target.Sensor2LuxMinimum = null;
        target.Sensor2LuxMaximum = null;
        target.DualSensorSampleCount = null;
    }

    private static void CopyToTargets(
        IReadOnlyDictionary<string, LightStateProfile> staged,
        IReadOnlyDictionary<string, LightStateProfile> targets)
    {
        foreach (var (id, candidate) in staged)
            CopyProfile(candidate, targets[id]);
    }

    private static void CopyProfile(LightStateProfile source, LightStateProfile target)
    {
        target.HasDualSensorCalibration = source.HasDualSensorCalibration;
        target.DualSensorCalibrationRequired = source.DualSensorCalibrationRequired;
        target.TriplePhotocellCalibrationRequired = source.TriplePhotocellCalibrationRequired;
        target.MeanLuxCenter = source.MeanLuxCenter;
        target.MeanLuxTolerance = source.MeanLuxTolerance;
        target.DifferenceLuxCenter = source.DifferenceLuxCenter;
        target.DifferenceLuxTolerance = source.DifferenceLuxTolerance;
        target.PhotocellAdcCenter = source.PhotocellAdcCenter;
        target.PhotocellAdcTolerance = source.PhotocellAdcTolerance;
        target.HasPhotocellCalibration = source.HasPhotocellCalibration;
        target.Photocell2AdcCenter = source.Photocell2AdcCenter;
        target.Photocell2AdcTolerance = source.Photocell2AdcTolerance;
        target.HasPhotocell2Calibration = source.HasPhotocell2Calibration;
        target.Photocell3AdcCenter = source.Photocell3AdcCenter;
        target.Photocell3AdcTolerance = source.Photocell3AdcTolerance;
        target.HasPhotocell3Calibration = source.HasPhotocell3Calibration;
        target.Sensor1LuxCenter = source.Sensor1LuxCenter;
        target.Sensor1LuxMinimum = source.Sensor1LuxMinimum;
        target.Sensor1LuxMaximum = source.Sensor1LuxMaximum;
        target.Sensor2LuxCenter = source.Sensor2LuxCenter;
        target.Sensor2LuxMinimum = source.Sensor2LuxMinimum;
        target.Sensor2LuxMaximum = source.Sensor2LuxMaximum;
        target.DualSensorSampleCount = source.DualSensorSampleCount;
    }

    private static bool TryChannel(string[] values, int start, out ushort center,
        out ushort tolerance, out bool calibrated)
    {
        center = 0;
        tolerance = 0;
        calibrated = false;
        return ushort.TryParse(values[start], NumberStyles.None, CultureInfo.InvariantCulture,
                   out center)
               && ushort.TryParse(values[start + 1], NumberStyles.None,
                   CultureInfo.InvariantCulture, out tolerance)
               && center <= 4095 && tolerance is >= 1 and <= 4095
               && TryFlag(values[start + 2], out calibrated);
    }

    private static bool TryFlag(string value, out bool flag)
    {
        flag = value switch { "0" => false, "1" => true, _ => false };
        return value is "0" or "1";
    }

    private static string Field(string part, string name)
    {
        var prefix = name + "=";
        if (!part.StartsWith(prefix, StringComparison.Ordinal)
            || part.Length == prefix.Length)
            throw new FormatException($"فیلد {name} در پاسخ برد وجود ندارد.");
        return part[prefix.Length..];
    }

    private static uint ToUnits(double value, int scale, uint maximum,
        string label, bool positive = false)
    {
        if (!double.IsFinite(value) || value < 0 || (positive && value <= 0))
            throw new InvalidOperationException($"{label} خارج از محدوده است.");
        var scaled = value * scale;
        var rounded = Math.Round(scaled, MidpointRounding.AwayFromZero);
        if (Math.Abs(scaled - rounded) > 1e-6 || rounded > maximum
            || (positive && rounded < 1))
            throw new InvalidOperationException($"{label} با دقت پروتکل برد قابل نمایش نیست.");
        return checked((uint)rounded);
    }

    private static int ToSignedUnits(double value, int scale, int maximum, string label)
    {
        if (!double.IsFinite(value))
            throw new InvalidOperationException($"{label} خارج از محدوده است.");
        var scaled = value * scale;
        var rounded = Math.Round(scaled, MidpointRounding.AwayFromZero);
        if (Math.Abs(scaled - rounded) > 1e-6 || rounded < -maximum || rounded > maximum)
            throw new InvalidOperationException($"{label} با دقت پروتکل برد قابل نمایش نیست.");
        return checked((int)rounded);
    }
}