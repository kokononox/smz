using Ams.UI.Models;

namespace Ams.UI.Services;

public enum LightStateClassificationKind
{
    Unknown,
    Invalid,
    Ambiguous,
    Candidate,
    Stable,
}

public sealed record LightStateClassification(
    LightStateClassificationKind Kind,
    double? Lux,
    LightStateProfile? Profile = null,
    double? Confidence = null,
    IReadOnlyList<LightStateProfile>? Matches = null,
    string? Diagnostic = null,
    int? PhotocellVotes = null)
{
    public static LightStateClassification Unknown(double? lux = null, string? diagnostic = null)
        => new(LightStateClassificationKind.Unknown, lux, Diagnostic: diagnostic);
}

/// <summary>
/// Pure deterministic state machine for light profiles. Overlap is always explicit: profile order
/// never chooses a winner. StableDuration suppresses transients; Hysteresis only holds the already
/// stable state just outside its normal range.
/// </summary>
public sealed class LightStateClassifier
{
    private readonly IReadOnlyList<LightStateProfile> _profiles;
    private string? _candidateId;
    private DateTimeOffset? _candidateSince;
    private string? _stableId;

    public LightStateClassifier(IEnumerable<LightStateProfile> profiles)
        => _profiles = profiles?.ToArray() ?? throw new ArgumentNullException(nameof(profiles));

    public LightStateClassification Update(double? lux, DateTimeOffset at, bool sampleIsFresh = true)
    {
        if (_profiles.Any(p => p.Enabled && p.IsValid
                               && (p.HasDualSensorCalibration
                                   || p.DualSensorCalibrationRequired
                                   || p.TriplePhotocellCalibrationRequired)))
        {
            Reset();
            return LightStateClassification.Unknown(
                lux, "چیدمان جفتی BH1750/فتوسل فعال است؛ تا تکمیل کالیبراسیون جفتی همهٔ محیط‌های فعال، تشخیص تک‌سنسور انجام نمی‌شود.");
        }
        if (!sampleIsFresh)
        {
            Reset();
            return LightStateClassification.Unknown(lux);
        }
        if (lux is not double value || !double.IsFinite(value) || value < 0)
        {
            Reset();
            return new LightStateClassification(LightStateClassificationKind.Invalid, lux);
        }

        var enabled = _profiles.Where(p => p.Enabled && p.IsValid).ToArray();
        var matches = enabled.Where(p => value >= p.LuxMin && value <= p.LuxMax).ToArray();
        if (matches.Length > 1)
        {
            Reset();
            return new LightStateClassification(
                LightStateClassificationKind.Ambiguous, value, Matches: matches);
        }

        if (matches.Length == 1)
        {
            var match = matches[0];
            if (_stableId == match.Id)
                return Stable(value, match);

            if (_candidateId != match.Id || _candidateSince is null || at < _candidateSince)
            {
                _candidateId = match.Id;
                _candidateSince = at;
                return Candidate(value, match);
            }

            if ((at - _candidateSince.Value).TotalMilliseconds < match.StableDurationMs)
                return Candidate(value, match);

            _stableId = match.Id;
            _candidateId = null;
            _candidateSince = null;
            return Stable(value, match);
        }

        var stable = enabled.FirstOrDefault(p => p.Id == _stableId);
        if (stable is not null
            && value >= Math.Max(0, stable.LuxMin - stable.HysteresisLux)
            && value <= stable.LuxMax + stable.HysteresisLux)
        {
            _candidateId = null;
            _candidateSince = null;
            return Stable(value, stable);
        }

        Reset();
        return LightStateClassification.Unknown(value);
    }

    /// <summary>
    /// Classifies a paired observation as (mean, signed contrast) while retaining the
    /// existing single-sensor behavior for entirely legacy profile sets.
    /// </summary>
    public LightStateClassification Update(
        double? lux1, double? lux2, DateTimeOffset at, bool sampleIsFresh = true)
        => Update(lux1, lux2, photocellAdc: null, at: at, sampleIsFresh: sampleIsFresh);

    /// <summary>
    /// Classifies paired BH1750 readings first. In triple-photocell mode, the three raw
    /// ADC readings may adjudicate only a genuinely ambiguous paired candidate set.
    /// </summary>
    public LightStateClassification Update(
        double? lux1,
        double? lux2,
        IReadOnlyList<ushort?>? photocellAdc,
        DateTimeOffset at,
        bool sampleIsFresh = true)
    {
        if (!sampleIsFresh)
        {
            Reset();
            return LightStateClassification.Unknown(lux1);
        }

        var enabled = _profiles.Where(p => p.Enabled && p.IsValid).ToArray();
        var paired = enabled.Where(p => p.HasDualSensorCalibration).ToArray();
        var dualModeRequired = enabled.Any(p =>
            p.HasDualSensorCalibration || p.DualSensorCalibrationRequired
            || p.TriplePhotocellCalibrationRequired);
        if (!dualModeRequired)
            return Update(lux1, at, sampleIsFresh: true);

        var triplePhotocellMode = enabled.Any(p => p.TriplePhotocellCalibrationRequired);
        if (paired.Length != enabled.Length)
        {
            Reset();
            return LightStateClassification.Unknown(
                lux1, triplePhotocellMode
                    ? "کالیبراسیون جفتی BH1750 ناقص است؛ همهٔ پروفایل‌های فعال باید در چیدمان سه‌فتوسلی کالیبره شوند."
                    : "کالیبراسیون دوحسگری ناقص است؛ همهٔ پروفایل‌های فعال باید با دو سنسور کالیبره شوند.");
        }

        if (!IsValidLux(lux1) || !IsValidLux(lux2))
        {
            Reset();
            return lux1 is null || lux2 is null
                ? LightStateClassification.Unknown(lux1, "خوانش معتبر هر دو سنسور لازم است.")
                : new LightStateClassification(LightStateClassificationKind.Invalid, lux1);
        }

        var firstLux = lux1!.Value;
        var secondLux = lux2!.Value;
        var mean = firstLux / 2.0 + secondLux / 2.0;
        var difference = secondLux - firstLux;
        if (!double.IsFinite(mean) || !double.IsFinite(difference))
        {
            Reset();
            return new LightStateClassification(LightStateClassificationKind.Invalid, lux1);
        }

        var matches = paired
            .Where(profile => DualLightCalibration.ObservationScore(profile, mean, difference) <= 1.0)
            .ToArray();
        if (matches.Length == 0)
        {
            var stable = paired.FirstOrDefault(p => p.Id == _stableId);
            if (stable is not null
                && DualLightCalibration.ObservationScoreWithHysteresis(stable, mean, difference) <= 1.0)
            {
                _candidateId = null;
                _candidateSince = null;
                return new LightStateClassification(
                    LightStateClassificationKind.Stable, mean, stable,
                    DualConfidence(mean, difference, stable));
            }

            Reset();
            return LightStateClassification.Unknown(mean);
        }

        LightStateProfile match;
        string? diagnostic = null;
        int? photocellVotes = null;
        if (matches.Length == 1)
        {
            match = matches[0];
        }
        else if (triplePhotocellMode
                 && TryPhotocellMajority(matches, photocellAdc, out var winner, out var votes))
        {
            match = winner;
            photocellVotes = votes;
            var voteCountDisplay = votes == 2 ? "۲" : "۳";
            diagnostic = $"ابهام BH1750 با توافق فتوسل‌ها برطرف شد: {voteCountDisplay} از ۳ کانال رأی دادند.";
        }
        else
        {
            Reset();
            var reason = triplePhotocellMode
                ? "ابهام BH1750 میان "
                  + string.Join(" / ", matches.Select(profile => profile.Name))
                  + " باقی است؛ برای انتخاب، دست‌کم ۲ رأی همسو از ۳ فتوسل لازم است."
                : null;
            return new LightStateClassification(
                LightStateClassificationKind.Ambiguous, mean, Matches: matches,
                Diagnostic: reason);
        }

        var confidence = DualConfidence(mean, difference, match);
        if (_stableId == match.Id)
            return new LightStateClassification(
                LightStateClassificationKind.Stable, mean, match, confidence,
                Diagnostic: diagnostic, PhotocellVotes: photocellVotes);

        if (_candidateId != match.Id || _candidateSince is null || at < _candidateSince)
        {
            _candidateId = match.Id;
            _candidateSince = at;
            return new LightStateClassification(
                LightStateClassificationKind.Candidate, mean, match, confidence,
                Diagnostic: diagnostic, PhotocellVotes: photocellVotes);
        }

        if ((at - _candidateSince.Value).TotalMilliseconds < match.StableDurationMs)
            return new LightStateClassification(
                LightStateClassificationKind.Candidate, mean, match, confidence,
                Diagnostic: diagnostic, PhotocellVotes: photocellVotes);

        _stableId = match.Id;
        _candidateId = null;
        _candidateSince = null;
        return new LightStateClassification(
            LightStateClassificationKind.Stable, mean, match, confidence,
            Diagnostic: diagnostic, PhotocellVotes: photocellVotes);
    }

    private bool TryPhotocellMajority(
        IReadOnlyList<LightStateProfile> candidates,
        IReadOnlyList<ushort?>? readings,
        out LightStateProfile winner,
        out int winningVotes)
    {
        winner = null!;
        winningVotes = 0;
        if (candidates.Count < 2 || readings is null || readings.Count < 3)
            return false;

        var votes = new Dictionary<string, (LightStateProfile Profile, int Count)>(
            StringComparer.Ordinal);
        for (var channel = 0; channel < 3; channel++)
        {
            var adc = readings[channel];
            if (adc is null || adc > 4095)
                continue;

            // A channel abstains if any BH candidate lacks a physical calibration
            // for it. It must not silently narrow the candidate set.
            if (candidates.Any(profile => !HasPhotocellCalibration(profile, channel)))
                continue;

            var ranges = BuildPhotocellRanges(channel);
            var channelMatches = candidates.Where(profile =>
            {
                var range = ranges[profile.Id];
                return adc.Value >= range.Low && adc.Value <= range.High;
            }).ToArray();
            if (channelMatches.Length != 1)
                continue;

            var profileMatch = channelMatches[0];
            var count = votes.TryGetValue(profileMatch.Id, out var current)
                ? current.Count
                : 0;
            votes[profileMatch.Id] = (profileMatch, count + 1);
        }

        var majorities = votes.Values.Where(vote => vote.Count >= 2).ToArray();
        if (majorities.Length != 1)
            return false;
        winner = majorities[0].Profile;
        winningVotes = majorities[0].Count;
        return true;
    }

    private Dictionary<string, (int Low, int High)> BuildPhotocellRanges(int channel)
    {
        var calibrated = _profiles
            .Where(profile => profile.IsValid && HasPhotocellCalibration(profile, channel))
            .Select((profile, index) =>
            {
                var (center, tolerance) = GetPhotocellCalibration(profile, channel);
                return (Profile: profile, Index: index, Center: center, Tolerance: tolerance,
                    Low: Math.Max(0, center - tolerance),
                    High: Math.Min(4095, center + tolerance));
            })
            .OrderBy(item => item.Center)
            .ThenBy(item => item.Index)
            .ToArray();

        for (var index = 1; index < calibrated.Length; index++)
        {
            var left = calibrated[index - 1];
            var right = calibrated[index];
            if (left.Center == right.Center || left.High < right.Low)
                continue;
            var middle = Math.Clamp((left.Center + right.Center) / 2,
                right.Low, left.High);
            calibrated[index - 1].High = middle;
            calibrated[index].Low = middle + 1;
        }

        return calibrated.ToDictionary(
            item => item.Profile.Id,
            item => (item.Low, item.High),
            StringComparer.Ordinal);
    }

    private static bool HasPhotocellCalibration(LightStateProfile profile, int channel)
        => channel switch
        {
            0 => profile.HasPhotocellCalibration,
            1 => profile.HasPhotocell2Calibration,
            2 => profile.HasPhotocell3Calibration,
            _ => false,
        };

    private static (int Center, int Tolerance) GetPhotocellCalibration(
        LightStateProfile profile, int channel)
        => channel switch
        {
            0 => (profile.PhotocellAdcCenter, profile.PhotocellAdcTolerance),
            1 => (profile.Photocell2AdcCenter, profile.Photocell2AdcTolerance),
            2 => (profile.Photocell3AdcCenter, profile.Photocell3AdcTolerance),
            _ => throw new ArgumentOutOfRangeException(nameof(channel)),
        };

    public void Reset()
    {
        _candidateId = null;
        _candidateSince = null;
        _stableId = null;
    }

    private static LightStateClassification Candidate(double lux, LightStateProfile profile)
        => new(LightStateClassificationKind.Candidate, lux, profile, Confidence(lux, profile));

    private static LightStateClassification Stable(double lux, LightStateProfile profile)
        => new(LightStateClassificationKind.Stable, lux, profile, Confidence(lux, profile));

    private static double Confidence(double lux, LightStateProfile profile)
    {
        if (profile.LuxTolerance == 0) return lux == profile.LuxCenter ? 1 : 0;
        return Math.Clamp(1 - Math.Abs(lux - profile.LuxCenter) / profile.LuxTolerance, 0, 1);
    }

    private static double DualConfidence(double meanLux, double differenceLux, LightStateProfile profile)
    {
        var score = DualLightCalibration.ObservationScore(profile, meanLux, differenceLux);
        return double.IsFinite(score) ? Math.Clamp(1 - Math.Sqrt(Math.Max(0, score)), 0, 1) : 0;
    }

    private static bool IsValidLux(double? value)
        => value is double lux && double.IsFinite(lux) && lux >= 0;
}
