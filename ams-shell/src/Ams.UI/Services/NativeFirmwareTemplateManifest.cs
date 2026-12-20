using System.Security.Cryptography;
using System.Text.Json;

namespace Ams.UI.Services;

public sealed record NativeFirmwareTemplateInfo(
    string Code,
    string FileName,
    string SourceCommit,
    string Sha256);

/// <summary>
/// Validates that a selected Native UF2 base belongs to the matching Alpha
/// soft-stop test bundle. This prevents exporting a project into an older or
/// mismatched firmware template from an unrelated download.
/// </summary>
public static class NativeFirmwareTemplateManifest
{
    public const int ExpectedSchema = 2;
    public const string ExpectedBundle = "alpha-softstop-test";
    private static readonly string[] RequiredFeatures =
    [
        "sensor-interlock-soft-stop-no-persistent-lock",
        "restart-guard-paused-until-desktop-and-startup-complete",
    ];

    public static NativeFirmwareTemplateInfo Validate(
        string templatePath,
        string? applicationDirectory = null)
    {
        if (string.IsNullOrWhiteSpace(templatePath))
            throw new InvalidDataException("فایل UF2 پایه انتخاب نشده است.");

        var fullTemplatePath = Path.GetFullPath(templatePath);
        if (!File.Exists(fullTemplatePath))
            throw new FileNotFoundException("فایل UF2 پایه پیدا نشد.", fullTemplatePath);

        var appDirectory = applicationDirectory ?? AppContext.BaseDirectory;
        var manifestPath = Path.Combine(appDirectory, "native-runtime", "index.json");
        if (!File.Exists(manifestPath))
            throw new InvalidDataException(
                "فهرست نسخهٔ فریمور این بسته پیدا نشد. Classroom Studio و پوشهٔ "
                + "native-runtime را از یک بستهٔ تست یکسان نصب/استخراج کن.");

        using var document = JsonDocument.Parse(File.ReadAllText(manifestPath));
        var root = document.RootElement;
        if (ReadInt(root, "schema") != ExpectedSchema ||
            ReadString(root, "bundle") != ExpectedBundle ||
            ReadString(root, "build_mode") != "alpha")
        {
            throw new InvalidDataException(
                "نسخهٔ بستهٔ فریمور با Classroom Studio سازگار نیست؛ بستهٔ Alpha "
                + "Soft-Stop TestBuild را دوباره استخراج کن.");
        }

        var sourceCommit = ReadString(root, "source_commit");
        if (sourceCommit.Length < 7)
            throw new InvalidDataException("شناسهٔ commit در manifest فریمور معتبر نیست.");

        var features = root.GetProperty("features").EnumerateArray()
            .Select(feature => feature.GetString() ?? string.Empty)
            .ToHashSet(StringComparer.Ordinal);
        if (RequiredFeatures.Any(feature => !features.Contains(feature)))
            throw new InvalidDataException(
                "فریمور پایه منطق توقف نرم/انتظار دسکتاپ موردنیاز را ندارد.");

        var fileName = Path.GetFileName(fullTemplatePath);
        JsonElement? selected = null;
        foreach (var template in root.GetProperty("templates").EnumerateArray())
        {
            if (string.Equals(ReadString(template, "file"), fileName,
                    StringComparison.OrdinalIgnoreCase))
            {
                selected = template;
                break;
            }
        }

        if (selected is null)
            throw new InvalidDataException(
                "این UF2 در manifest بستهٔ فعلی ثبت نشده است. یک قالب از پوشهٔ "
                + "native-runtime همین بسته انتخاب کن.");

        var entry = selected.Value;
        var expectedHash = ReadString(entry, "sha256").ToLowerInvariant();
        if (expectedHash.Length != 64 ||
            expectedHash.Any(character => !Uri.IsHexDigit(character)))
            throw new InvalidDataException("SHA-256 قالب UF2 در manifest معتبر نیست.");

        using var stream = File.OpenRead(fullTemplatePath);
        var actualHash = Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
        if (!CryptographicOperations.FixedTimeEquals(
                Convert.FromHexString(actualHash), Convert.FromHexString(expectedHash)))
        {
            throw new InvalidDataException(
                "هش UF2 انتخاب‌شده با manifest این بسته نمی‌خواند؛ احتمالاً قالب قدیمی "
                + "یا دستکاری‌شده است. یک قالب از همین بسته انتخاب کن.");
        }

        return new NativeFirmwareTemplateInfo(
            ReadString(entry, "code"), fileName, sourceCommit, actualHash);
    }

    private static int ReadInt(JsonElement element, string property)
        => element.TryGetProperty(property, out var value) && value.TryGetInt32(out var result)
            ? result
            : -1;

    private static string ReadString(JsonElement element, string property)
        => element.TryGetProperty(property, out var value) &&
           value.ValueKind == JsonValueKind.String
            ? value.GetString() ?? string.Empty
            : string.Empty;
}