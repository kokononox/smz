namespace Ams.UI.Models;

/// <summary>One raw ADC reading from an experimental bare-LDR input.</summary>
public sealed record PhotocellChannelSample(
    int Number,
    int Gpio,
    ushort? AdcRaw,
    uint? Millivolts,
    uint? AgeMs);

/// <summary>Read-only ADC telemetry for the available photocell channels.</summary>
public sealed record PhotocellTelemetrySample(
    PhotocellTelemetryStatus Status,
    IReadOnlyList<PhotocellChannelSample> Channels,
    DateTimeOffset ReceivedAt,
    string RawReply)
{
    public bool IsSuccess => Status == PhotocellTelemetryStatus.Ok;

    public PhotocellChannelSample? GetChannel(int number)
        => Channels.FirstOrDefault(channel => channel.Number == number);
}

public enum PhotocellTelemetryStatus
{
    Ok,
    NoSample,
    Unsupported,
}