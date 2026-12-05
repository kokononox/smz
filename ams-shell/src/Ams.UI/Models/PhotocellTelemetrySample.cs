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
    public ushort? AdcRaw2 { get; init; }
    public uint? Millivolts2 { get; init; }
    public uint? AgeMs2 { get; init; }
    public ushort? AdcRaw3 { get; init; }
    public uint? Millivolts3 { get; init; }
    public uint? AgeMs3 { get; init; }
    public bool HasSecondSensorData => AdcRaw2.HasValue
        && Millivolts2.HasValue && AgeMs2.HasValue;
    public bool HasThirdSensorData => AdcRaw3.HasValue
        && Millivolts3.HasValue && AgeMs3.HasValue;
}

public enum PhotocellTelemetryStatus
{
    Ok,
    NoSample,
    Unsupported,
}