namespace Ams.UI.Models;

/// <summary>Raw read-only ADC telemetry from the experimental LDR input.</summary>
public sealed record PhotocellTelemetrySample(
    PhotocellTelemetryStatus Status,
    ushort? AdcRaw,
    uint? Millivolts,
    uint? AgeMs,
    DateTimeOffset ReceivedAt,
    string RawReply)
{
    public bool IsSuccess => Status == PhotocellTelemetryStatus.Ok;
}

public enum PhotocellTelemetryStatus
{
    Ok,
    NoSample,
    Unsupported,
}