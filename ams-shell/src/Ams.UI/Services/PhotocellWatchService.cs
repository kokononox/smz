using System.Diagnostics;

using Ams.UI.Models;

namespace Ams.UI.Services;

/// <summary>
/// Serially polls all experimental photocell inputs. Older boards fall back to the
/// original single-channel PHOTO? response.
/// </summary>
public sealed class PhotocellWatchService : IAsyncDisposable
{
    public const int DefaultIntervalMs = 250;
    private static readonly HashSet<int> AllowedIntervalsMs = new() { 100, 250, 500, 1000 };
    private readonly IBoardBridge _bridge;
    private readonly object _gate = new();
    private CancellationTokenSource? _runCts;
    private Task? _runner;

    public PhotocellWatchService(IBoardBridge bridge)
        => _bridge = bridge ?? throw new ArgumentNullException(nameof(bridge));

    public event Action<PhotocellTelemetrySample>? SampleReceived;
    public event Action<Exception>? WatchFaulted;

    public bool IsRunning
    {
        get { lock (_gate) return _runner is { IsCompleted: false }; }
    }

    public Task StartAsync(TimeSpan interval, CancellationToken ct = default)
    {
        var intervalMs = checked((int)interval.TotalMilliseconds);
        if (!AllowedIntervalsMs.Contains(intervalMs) || interval != TimeSpan.FromMilliseconds(intervalMs))
            throw new ArgumentOutOfRangeException(
                nameof(interval), "Interval must be exactly 100, 250, 500, or 1000 ms.");
        if (_bridge.State != BridgeState.Connected)
            throw new InvalidOperationException("Bridge must be connected before photocell Watch starts.");

        lock (_gate)
        {
            if (_runner is { IsCompleted: false })
                throw new InvalidOperationException("Photocell Watch is already running.");
            _runCts?.Dispose();
            _runCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            _runner = RunAsync(interval, _runCts.Token);
        }
        return Task.CompletedTask;
    }

    public async Task StopAsync()
    {
        Task? runner;
        CancellationTokenSource? cts;
        lock (_gate)
        {
            runner = _runner;
            cts = _runCts;
            cts?.Cancel();
        }
        if (runner is null) return;
        try { await runner.ConfigureAwait(false); }
        catch (OperationCanceledException) { }
        finally
        {
            lock (_gate)
            {
                if (ReferenceEquals(_runner, runner))
                {
                    _runner = null;
                    _runCts = null;
                    cts?.Dispose();
                }
            }
        }
    }

    private async Task RunAsync(TimeSpan interval, CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && _bridge.State == BridgeState.Connected)
        {
            var elapsed = Stopwatch.StartNew();
            try
            {
                var sample = await ReadSampleAsync(ct).ConfigureAwait(false);
                SampleReceived?.Invoke(sample);
                if (sample.Status == PhotocellTelemetryStatus.Unsupported)
                    break;
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested)
            {
                break;
            }
            catch (Exception ex)
            {
                WatchFaulted?.Invoke(ex);
                break;
            }

            var remaining = interval - elapsed.Elapsed;
            if (remaining > TimeSpan.Zero)
                await Task.Delay(remaining, ct).ConfigureAwait(false);
        }
    }

    private async Task<PhotocellTelemetrySample> ReadSampleAsync(CancellationToken ct)
    {
        var reply = await _bridge.SendAsync("PHOTO3?", timeoutSeconds: 2, ct).ConfigureAwait(false);
        var sample = LightTelemetryParser.ParsePhotocell(reply);
        if (sample.Status != PhotocellTelemetryStatus.Unsupported)
            return sample;

        var legacyReply = await _bridge.SendAsync("PHOTO?", timeoutSeconds: 2, ct).ConfigureAwait(false);
        return LightTelemetryParser.ParsePhotocell(legacyReply);
    }

    public async ValueTask DisposeAsync() => await StopAsync().ConfigureAwait(false);
}