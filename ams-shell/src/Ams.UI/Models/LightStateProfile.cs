using System.Text.Json.Serialization;

namespace Ams.UI.Models;

/// <summary>Editable app-level light signature. Bounds are derived and never allow physical negative Lux.</summary>
public class LightStateProfile
{
    /// <summary>Minimum paired classifier tolerance for each derived M/Δ axis, in Lux.</summary>
    public const double MinimumDualAxisToleranceLux = 2.0;
    public const int MeanLuxToleranceUnitsPerLux = 20;
    public const int DifferenceLuxToleranceUnitsPerLux = 10;
    public const int DefaultPhotocellAdcTolerance = 150;

    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public bool Enabled { get; set; } = true;
    private double _luxCenter;
    private double _luxTolerance = 2;
    public double LuxCenter
    {
        get => _luxCenter;
        set { if (_luxCenter != value) { _luxCenter = value; LuxLowOverride = LuxHighOverride = null; } }
    }
    public double LuxTolerance
    {
        get => _luxTolerance;
        set { if (_luxTolerance != value) { _luxTolerance = value; LuxLowOverride = LuxHighOverride = null; } }
    }
    // A fitted range can be asymmetric around the measured centre. Null means
    // derive a fresh symmetric range from the editable centre and tolerance.
    public double? LuxLowOverride { get; set; }
    public double? LuxHighOverride { get; set; }
    /// <summary>
    /// When true this profile is calibrated and classified using both fixed-position sensors.
    /// Sensor 2 must remain the same physical sensor and order used during calibration.
    /// </summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool HasDualSensorCalibration { get; set; }
    /// <summary>
    /// Paired calibration is required for the active layout, but this profile has not yet
    /// been calibrated in that layout. This prevents fallback to stale single-sensor data.
    /// </summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool DualSensorCalibrationRequired { get; set; }
    /// <summary>
    /// The active native Guard layout uses all three photocell channels.
    /// Preserves the v9 export format after importing or synchronizing a board.
    /// </summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool TriplePhotocellCalibrationRequired { get; set; }
    /// <summary>Center of (L1 + L2) / 2, in Lux.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double MeanLuxCenter { get; set; }
    /// <summary>Positive half-width of the calibrated mean-Lux range.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double MeanLuxTolerance { get; set; }
    /// <summary>Center of the signed contrast L2 - L1, in Lux.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double DifferenceLuxCenter { get; set; }
    /// <summary>Positive half-width of the calibrated signed-contrast range.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double DifferenceLuxTolerance { get; set; }
    /// <summary>Raw ADC center captured during the board's paired physical calibration.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public int PhotocellAdcCenter { get; set; }
    /// <summary>Half-width of this profile's photocell window, in raw ADC counts.</summary>
    public int PhotocellAdcTolerance { get; set; } = DefaultPhotocellAdcTolerance;
    /// <summary>True only after the board has captured a physical photocell center.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool HasPhotocellCalibration { get; set; }
    /// <summary>Raw ADC center for the second fixed-position photocell.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public int Photocell2AdcCenter { get; set; }
    /// <summary>Second photocell's per-profile half-width, in raw ADC counts.</summary>
    public int Photocell2AdcTolerance { get; set; } = DefaultPhotocellAdcTolerance;
    /// <summary>True only after the second photocell has a stored center.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool HasPhotocell2Calibration { get; set; }
    /// <summary>Raw ADC center for the third fixed-position photocell.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public int Photocell3AdcCenter { get; set; }
    /// <summary>Third photocell's per-profile half-width, in raw ADC counts.</summary>
    public int Photocell3AdcTolerance { get; set; } = DefaultPhotocellAdcTolerance;
    /// <summary>True only after the third photocell has a stored center.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool HasPhotocell3Calibration { get; set; }
    /// <summary>
    /// When true, dual calibration derives tolerances from robust sample spread and
    /// reduces them only as far as the observed-noise floor permits separation.
    /// False preserves user-edited M/Δ tolerances during later calibrations.
    /// </summary>
    public bool UseAutomaticDualTolerance { get; set; } = true;
    /// <summary>
    /// Indicates whether both paired tolerances meet the UI/firmware minimum and
    /// can be represented exactly by the board's fixed-point descriptor.
    /// Kept separate from IsValid so older stored profiles remain readable.
    /// </summary>
    [JsonIgnore]
    public bool HasValidDualAxisTolerances =>
        !HasDualSensorCalibration
        || (IsValidDualAxisTolerance(MeanLuxTolerance, MeanLuxToleranceUnitsPerLux)
            && IsValidDualAxisTolerance(
                DifferenceLuxTolerance, DifferenceLuxToleranceUnitsPerLux));

    public static bool IsValidDualAxisTolerance(double tolerance, int unitsPerLux)
    {
        if (!double.IsFinite(tolerance) || tolerance < MinimumDualAxisToleranceLux
            || tolerance > 1_000_000 || unitsPerLux <= 0)
            return false;
        var units = tolerance * unitsPerLux;
        return double.IsFinite(units)
               && Math.Abs(units - Math.Round(units)) < 0.000001;
    }
    /// <summary>
    /// Raw paired-sample summary from the most recent dual calibration. These values
    /// make both physical sensor positions inspectable; classification still uses M/D.
    /// Null means the profile predates raw-channel summaries or has not been paired-calibrated.
    /// </summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor1LuxCenter { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor1LuxMinimum { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor1LuxMaximum { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor2LuxCenter { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor2LuxMinimum { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? Sensor2LuxMaximum { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? DualSensorSampleCount { get; set; }
    public int StableDurationMs { get; set; } = 750;
    public double HysteresisLux { get; set; } = 1;
    /// <summary>
    /// Board-only re-arm delay for transient light overlays. Only repeat-person
    /// Targeted/Whisper profiles use it; new-person and durable scenes keep zero.
    /// </summary>
    public int LightCooldownMs { get; set; }
    /// <summary>
    /// One of the 100 built-in calibration motifs; zero selects Custom.
    /// Targeted New/Repeat also use their distinct motif as the runtime notice.
    /// </summary>
    // -1 is the deserialization sentinel for profile files created before this
    // property existed. Normalize migrates it to that environment's legacy cue.
    public int CalibrationCue { get; set; } = -1;
    /// <summary>Custom freq:duration,gap sequence. Used only when CalibrationCue is zero.</summary>
    public string CalibrationCuePattern { get; set; } = "900:120,45;1200:200";
    public int CalibrationCueVolume { get; set; } = 100;
    public string CalibrationCueEnvelope { get; set; } = "sharp";
    public int CalibrationCueTempo { get; set; } = 100;
    public int CalibrationCueStyleVersion { get; set; }

    [JsonIgnore] public double LuxMin => LuxLowOverride ?? Math.Max(0, LuxCenter - LuxTolerance);
    [JsonIgnore] public double LuxMax => LuxHighOverride ?? (LuxCenter + LuxTolerance);
    [JsonIgnore]
    private bool HasAnyDualSensorSampleSummary =>
        Sensor1LuxCenter is not null || Sensor1LuxMinimum is not null || Sensor1LuxMaximum is not null
        || Sensor2LuxCenter is not null || Sensor2LuxMinimum is not null || Sensor2LuxMaximum is not null
        || DualSensorSampleCount is not null;
    [JsonIgnore]
    private bool DualSensorSampleSummaryIsValid
    {
        get
        {
            if (!HasAnyDualSensorSampleSummary) return true;
            return HasDualSensorCalibration
                   && DualSensorSampleCount is >= 5
                   && ValidSampleAxis(Sensor1LuxMinimum, Sensor1LuxCenter, Sensor1LuxMaximum)
                   && ValidSampleAxis(Sensor2LuxMinimum, Sensor2LuxCenter, Sensor2LuxMaximum);
        }
    }

    private static bool ValidSampleAxis(double? minimum, double? center, double? maximum)
        => minimum is double min && double.IsFinite(min) && min >= 0
           && center is double mid && double.IsFinite(mid) && mid >= min
           && maximum is double max && double.IsFinite(max) && max >= mid;

    [JsonIgnore] public bool IsValid =>
        !string.IsNullOrWhiteSpace(Id)
        && !string.IsNullOrWhiteSpace(Name)
        && double.IsFinite(LuxCenter) && LuxCenter >= 0
        && double.IsFinite(LuxTolerance) && LuxTolerance >= 0
        && (LuxLowOverride is null) == (LuxHighOverride is null)
        && double.IsFinite(LuxMin) && double.IsFinite(LuxMax)
        && LuxMin >= 0 && LuxMin <= LuxCenter && LuxCenter <= LuxMax
        && (!HasDualSensorCalibration
            || (double.IsFinite(MeanLuxCenter) && MeanLuxCenter >= 0
                && double.IsFinite(MeanLuxTolerance) && MeanLuxTolerance > 0
                && double.IsFinite(DifferenceLuxCenter)
                && double.IsFinite(DifferenceLuxTolerance) && DifferenceLuxTolerance > 0))
        && PhotocellAdcTolerance is >= 1 and <= 4095
        && PhotocellAdcCenter is >= 0 and <= 4095
        && Photocell2AdcTolerance is >= 1 and <= 4095
        && Photocell2AdcCenter is >= 0 and <= 4095
        && Photocell3AdcTolerance is >= 1 and <= 4095
        && Photocell3AdcCenter is >= 0 and <= 4095
        && DualSensorSampleSummaryIsValid
        && StableDurationMs >= 0
        && double.IsFinite(HysteresisLux) && HysteresisLux >= 0
        && LightCooldownMs is >= 0 and <= 3600000
        && CalibrationCue is >= -1 and <= 100
        && CalibrationCueVolume is >= 1 and <= 100
        && CalibrationCueTempo is >= 25 and <= 400
        && CalibrationCueEnvelope is "sharp" or "smooth" or "fade-in" or "fade-out";

    /// <summary>Creates an independent copy for validating a proposal before mutating the profile.</summary>
    public LightStateProfile Copy() => (LightStateProfile)MemberwiseClone();
}

/// <summary>A formerly hard-coded firmware cue exposed through Classroom Studio.</summary>
public sealed class BuzzerSystemCueProfile : LightStateProfile
{
    public int NumericId { get; set; }
}

public static class BuzzerSystemCueDefaults
{
    public static List<BuzzerSystemCueProfile> Create() =>
    [
        Cue(1, "start", "دکمه فیزیکی شروع", 9),
        Cue(2, "stop", "دکمه فیزیکی توقف", 10),
        Cue(3, "pause", "دکمه فیزیکی مکث", 11),
        Cue(4, "resume", "دکمه فیزیکی ادامه", 12),
        Cue(5, "timeout", "Timeout / هشدار", 13),
        Cue(6, "error", "Error / خطا", 14),
        Cue(7, "whisper", "ویسپر جدید", 15),
        Cue(8, "whisper-repeat", "ویسپر تکراری", 16),
        Cue(9, "calibration-enter", "ورود به کالیبراسیون", 17),
        Cue(10, "calibration-exit", "خروج از کالیبراسیون", 18),
        Cue(11, "calibration-error", "خطای کالیبراسیون", 19),
        Cue(12, "calibration-success", "ذخیره موفق کالیبراسیون", 20),
        Cue(13, "calibration-complete", "تکمیل همه مراحل کالیبراسیون", 21),
        Cue(14, "calibration-record-light", "شروع ثبت نور", 22),
        Cue(15, "calibration-record-sound", "شروع ثبت صدا", 23),
        Cue(16, "calibration-sound-target", "رسیدن صدا به هدف", 24),
        Cue(17, "transition-1", "گذار محیط ۱", 25),
        Cue(18, "transition-2", "گذار محیط ۲", 26),
        Cue(19, "transition-3", "گذار محیط ۳", 27),
        Cue(20, "transition-4", "گذار محیط ۴", 28),
        Cue(21, "transition-5", "گذار محیط ۵", 29),
        Cue(22, "transition-6", "گذار محیط ۶", 30),
        Cue(23, "watchdog", "آژیر Watchdog", 31),
    ];

    private static BuzzerSystemCueProfile Cue(int numericId, string id, string name, int catalogId)
    {
        var preset = CalibrationCueCatalog.Get(catalogId);
        return new BuzzerSystemCueProfile
        {
            NumericId = numericId, Id = id, Name = name, CalibrationCue = catalogId,
            CalibrationCuePattern = preset.Pattern, CalibrationCueVolume = preset.Volume,
            CalibrationCueEnvelope = preset.Envelope, CalibrationCueTempo = preset.Tempo,
            CalibrationCueStyleVersion = 1,
        };
    }
}

public static class LightStateDefaults
{
    /// <summary>Phase-four emergency fallback values; the packaged JSON is the hardware source.</summary>
    public static List<LightStateProfile> CreateInitialProfiles() => new()
    {
        Profile("desktop", "دسکتاپ", 59, 1, tolerance: 1),
        Profile("login-or-dc", "صفحه لاگین یا DC", 74, 2, tolerance: 13.5),
        Profile("character-dashboard", "داشبورد انتخاب کرکترها", 43, 3, tolerance: 1),
        Profile("entering-game-loading", "صفحه لود ورود به بازی", 3, 4, tolerance: 1),
        Profile("game", "محیط بازی", 33, 5, tolerance: 0.7),
        Profile("targeted", "تارگت شدن — فرد جدید", 36.7, 6, tolerance: 0.5),
        Profile("targeted-repeat", "تارگت شدن — فرد تکراری", 39, 9, 60000, tolerance: 0.5),
        Profile("whisper", "ویسپر افراد جدید", 100, 7, tolerance: 1),
        Profile("whisper-repeat", "ویسپر افراد تکراری", 23, 8, 1000000, tolerance: 2.5),
    };

    private static LightStateProfile Profile(string id, string name, double center, int cue,
        int lightCooldownMs = 0, double tolerance = 2)
    {
        var preset = CalibrationCueCatalog.Get(cue);
        return new LightStateProfile
        {
            Id = id,
            Name = name,
            LuxCenter = center,
            LuxTolerance = tolerance,
            StableDurationMs = 750,
            HysteresisLux = 1,
            LightCooldownMs = lightCooldownMs,
            CalibrationCue = cue,
            CalibrationCuePattern = preset.Pattern,
            CalibrationCueVolume = preset.Volume,
            CalibrationCueEnvelope = preset.Envelope,
            CalibrationCueTempo = preset.Tempo,
            CalibrationCueStyleVersion = 1,
        };
    }
}
