using Ams.UI.Models;
using Ams.UI.Services;
using System.Text;
using CommunityToolkit.Mvvm.Input;

namespace Ams.UI.ViewModels;

public partial class MainViewModel
{
    private readonly Queue<(DateTimeOffset At, double Lux)> _lightHistory = new();
    private readonly Queue<double> _lightMedianWindow = new();
    private readonly Queue<double> _light2MedianWindow = new();
    private readonly List<LightTelemetryCaptureRecord> _lightCaptureRecords = new();
    private const int MaxLightCaptureRecords = 100_000;
    private string _lightCaptureLabel = string.Empty;
    private string _activeLightCaptureLabel = string.Empty;
    private bool _isLightCaptureRunning;
    private string _lightCaptureStatusText = "برای شروع، برچسب محیط را وارد کنید.";
    private LightWatchService? _lightWatch;
    private IBoardBridge? _lightWatchBridge;
#if PHOTOCELL_EXPERIMENT
    private PhotocellWatchService? _photocellWatch;
    private PhotocellTelemetrySample? _lastPhotocellTelemetry;
    private string _photocellAdcDisplay = "—";
    private string _photocellVoltageDisplay = "—";
    private string _photocellAgeDisplay = "—";
    private string _photocellStatusDisplay = "در انتظار نمونهٔ زنده";
    private string _photocell2AdcDisplay = "—";
    private string _photocell2VoltageDisplay = "—";
    private string _photocell2AgeDisplay = "—";
    private string _photocell2StatusDisplay = "در انتظار نمونهٔ زنده";
    private string _photocell3AdcDisplay = "—";
    private string _photocell3VoltageDisplay = "—";
    private string _photocell3AgeDisplay = "—";
    private string _photocell3StatusDisplay = "در انتظار نمونهٔ زنده";
#endif
    private System.Windows.Threading.DispatcherTimer? _lightFreshnessTimer;
    private DateTimeOffset? _lastSuccessfulLightAt;
    private int _activeLightIntervalMs = LightWatchService.DefaultIntervalMs;
    private int _selectedLightWatchIntervalMs = LightWatchService.DefaultIntervalMs;
    private bool _isLightWatchRunning;
    private double? _currentLux;
    private double? _currentLux2;
    private string _lightSensor1SampleAgeDisplay = "—";
    private string _lightSensor2StatusDisplay = "منتظر نمونهٔ زنده";
    private string _lightSensor2SampleAgeDisplay = "—";
    private string _lightSensorStatus = "بدون داده";
    private string _lightSensorMode = "—";
    private string _lastLightSampleText = "هنوز نمونه‌ای دریافت نشده";
    private string _lightFreshnessText = "بدون نمونه معتبر";
    private double? _lightMinimum;
    private double? _lightMaximum;
    private double? _lightAverage;
    private int _lightChartVersion;

    public IReadOnlyList<int> LightWatchIntervalsMs { get; } = new[] { 100, 250, 500, 1000 };

    public int SelectedLightWatchIntervalMs
    {
        get => _selectedLightWatchIntervalMs;
        set => SetProperty(ref _selectedLightWatchIntervalMs, value);
    }

    public bool IsLightWatchRunning
    {
        get => _isLightWatchRunning;
        private set
        {
            if (!SetProperty(ref _isLightWatchRunning, value)) return;
            OnPropertyChanged(nameof(LightWatchButtonText));
#if PHOTOCELL_EXPERIMENT
            NotifyPhotocellThresholdPreviewChanged();
#endif
        }
    }

    public string LightWatchButtonText => IsLightWatchRunning ? "توقف پایش" : "شروع پایش";

    public string LightCaptureLabel
    {
        get => _lightCaptureLabel;
        set => SetProperty(ref _lightCaptureLabel, value);
    }
    public bool IsLightCaptureRunning
    {
        get => _isLightCaptureRunning;
        private set
        {
            if (!SetProperty(ref _isLightCaptureRunning, value)) return;
            OnPropertyChanged(nameof(LightCaptureButtonText));
            OnPropertyChanged(nameof(CanEditLightCaptureLabel));
        }
    }
    public bool CanEditLightCaptureLabel => !IsLightCaptureRunning;
    public string LightCaptureButtonText => IsLightCaptureRunning ? "پایان ثبت" : "شروع ثبت";
    public string LightCaptureCountDisplay => $"تعداد نمونه‌های ذخیره‌شده در حافظه: {_lightCaptureRecords.Count:N0}";
    public string LightCaptureStatusText { get => _lightCaptureStatusText; private set => SetProperty(ref _lightCaptureStatusText, value); }

    [RelayCommand]
    private async Task ToggleLightCapture()
    {
        if (IsLightCaptureRunning)
        {
            IsLightCaptureRunning = false;
            LightCaptureStatusText = $"ثبت «{_activeLightCaptureLabel}» متوقف شد؛ داده‌ها نگه داشته شدند.";
            return;
        }

        var label = LightCaptureLabel.Trim();
        if (label.Length == 0)
        {
            LightCaptureStatusText = "برای ثبت نمونه، ابتدا برچسب محیط را وارد کنید.";
            return;
        }
        if (!IsLightWatchRunning)
        {
            await StartLightWatchAsync();
            if (!IsLightWatchRunning)
            {
                LightCaptureStatusText = "ثبت آغاز نشد؛ اتصال برد و پایش را بررسی کنید.";
                return;
            }
        }
        _activeLightCaptureLabel = label;
        IsLightCaptureRunning = true;
        LightCaptureStatusText = $"در حال ثبت داده‌های خام برای «{_activeLightCaptureLabel}».";
    }

    [RelayCommand]
    private void ExportLightCapture()
    {
        if (_lightCaptureRecords.Count == 0)
        {
            LightCaptureStatusText = "هنوز نمونه‌ای برای صدور وجود ندارد.";
            return;
        }
        var dialog = new Microsoft.Win32.SaveFileDialog
        {
            Title = "صدور تله‌متری دو سنسور به CSV",
            Filter = "CSV (*.csv)|*.csv|همه فایل‌ها (*.*)|*.*",
            FileName = $"light-capture-{DateTime.Now:yyyyMMdd-HHmmss}.csv",
            AddExtension = true,
            DefaultExt = ".csv",
        };
        if (dialog.ShowDialog() != true) return;
        try
        {
            File.WriteAllText(dialog.FileName, LightTelemetryCsvExporter.ToCsv(_lightCaptureRecords), new UTF8Encoding(true));
            LightCaptureStatusText = $"{_lightCaptureRecords.Count:N0} نمونه در فایل CSV ذخیره شد.";
        }
        catch (Exception ex)
        {
            LightCaptureStatusText = "ذخیره CSV ناموفق بود: " + ex.Message;
        }
    }

    public double? CurrentLux
    {
        get => _currentLux;
        private set
        {
            if (!SetProperty(ref _currentLux, value)) return;
            OnPropertyChanged(nameof(CurrentLuxDisplay));
        }
    }
    public string CurrentLuxDisplay => CurrentLux is double value ? value.ToString("0.0") : "—";

    public double? CurrentLux2
    {
        get => _currentLux2;
        private set
        {
            if (!SetProperty(ref _currentLux2, value)) return;
            OnPropertyChanged(nameof(CurrentLux2Display));
        }
    }
    public string CurrentLux2Display => CurrentLux2 is double value ? value.ToString("0.0") : "—";
    public string LightSensor1SampleAgeDisplay
    {
        get => _lightSensor1SampleAgeDisplay;
        private set => SetProperty(ref _lightSensor1SampleAgeDisplay, value);
    }
    public string LightSensor2StatusDisplay
    {
        get => _lightSensor2StatusDisplay;
        private set => SetProperty(ref _lightSensor2StatusDisplay, value);
    }
    public string LightSensor2SampleAgeDisplay
    {
        get => _lightSensor2SampleAgeDisplay;
        private set => SetProperty(ref _lightSensor2SampleAgeDisplay, value);
    }
#if PHOTOCELL_EXPERIMENT
    public string PhotocellAdcDisplay
    {
        get => _photocellAdcDisplay;
        private set => SetProperty(ref _photocellAdcDisplay, value);
    }
    public string PhotocellVoltageDisplay
    {
        get => _photocellVoltageDisplay;
        private set => SetProperty(ref _photocellVoltageDisplay, value);
    }
    public string PhotocellAgeDisplay
    {
        get => _photocellAgeDisplay;
        private set => SetProperty(ref _photocellAgeDisplay, value);
    }
    public string PhotocellStatusDisplay
    {
        get => _photocellStatusDisplay;
        private set => SetProperty(ref _photocellStatusDisplay, value);
    }
    public string Photocell2AdcDisplay
    {
        get => _photocell2AdcDisplay;
        private set => SetProperty(ref _photocell2AdcDisplay, value);
    }
    public string Photocell2VoltageDisplay
    {
        get => _photocell2VoltageDisplay;
        private set => SetProperty(ref _photocell2VoltageDisplay, value);
    }
    public string Photocell2AgeDisplay
    {
        get => _photocell2AgeDisplay;
        private set => SetProperty(ref _photocell2AgeDisplay, value);
    }
    public string Photocell2StatusDisplay
    {
        get => _photocell2StatusDisplay;
        private set => SetProperty(ref _photocell2StatusDisplay, value);
    }
    public string Photocell3AdcDisplay
    {
        get => _photocell3AdcDisplay;
        private set => SetProperty(ref _photocell3AdcDisplay, value);
    }
    public string Photocell3VoltageDisplay
    {
        get => _photocell3VoltageDisplay;
        private set => SetProperty(ref _photocell3VoltageDisplay, value);
    }
    public string Photocell3AgeDisplay
    {
        get => _photocell3AgeDisplay;
        private set => SetProperty(ref _photocell3AgeDisplay, value);
    }
    public string Photocell3StatusDisplay
    {
        get => _photocell3StatusDisplay;
        private set => SetProperty(ref _photocell3StatusDisplay, value);
    }
#endif

    public string LightSensorStatus { get => _lightSensorStatus; private set => SetProperty(ref _lightSensorStatus, value); }
    public string LightSensorMode { get => _lightSensorMode; private set => SetProperty(ref _lightSensorMode, value); }
    public string LastLightSampleText { get => _lastLightSampleText; private set => SetProperty(ref _lastLightSampleText, value); }
    public string LightFreshnessText { get => _lightFreshnessText; private set => SetProperty(ref _lightFreshnessText, value); }

    public double? LightMinimum
    {
        get => _lightMinimum;
        private set { if (SetProperty(ref _lightMinimum, value)) OnPropertyChanged(nameof(LightMinimumDisplay)); }
    }
    public double? LightMaximum
    {
        get => _lightMaximum;
        private set { if (SetProperty(ref _lightMaximum, value)) OnPropertyChanged(nameof(LightMaximumDisplay)); }
    }
    public double? LightAverage
    {
        get => _lightAverage;
        private set
        {
            if (!SetProperty(ref _lightAverage, value)) return;
            OnPropertyChanged(nameof(LightAverageDisplay));
            OnPropertyChanged(nameof(LightSpreadDisplay));
        }
    }
    public string LightMinimumDisplay => LightMinimum is double value ? value.ToString("0.0") : "—";
    public string LightMaximumDisplay => LightMaximum is double value ? value.ToString("0.0") : "—";
    public string LightAverageDisplay => LightAverage is double value ? value.ToString("0.0") : "—";
    public string LightSpreadDisplay => LightMinimum is double lo && LightMaximum is double hi ? (hi - lo).ToString("0.0") : "—";
    public int LightChartVersion { get => _lightChartVersion; private set => SetProperty(ref _lightChartVersion, value); }

    [RelayCommand]
    private async Task ToggleLightWatch()
    {
        if (IsLightWatchRunning) await StopLightWatchAsync();
        else await StartLightWatchAsync();
    }

    private async Task StartLightWatchAsync()
    {
        if (_bridge is null || Connection != ConnectionState.Connected || _bridge.State != BridgeState.Connected)
        {
            LightSensorStatus = "برد متصل نیست";
            Log("light watch: connect the Pico first");
            return;
        }

        await StopLightWatchAsync();
        _activeLightIntervalMs = SelectedLightWatchIntervalMs;
        var service = new LightWatchService(_bridge);
        service.SampleReceived += OnLightSampleReceived;
        service.WatchFaulted += OnLightWatchFaulted;
        _bridge.StateChanged += OnLightBridgeStateChanged;
        _lightWatch = service;
        _lightWatchBridge = _bridge;
        try
        {
            await service.StartAsync(TimeSpan.FromMilliseconds(_activeLightIntervalMs));
            IsLightWatchRunning = true;
            LightSensorStatus = "در انتظار اولین نمونه";
            EnsureLightFreshnessTimer();
            Log($"light watch started — interval {_activeLightIntervalMs} ms, read-only");
#if PHOTOCELL_EXPERIMENT
            var photocell = new PhotocellWatchService(_bridge);
            photocell.SampleReceived += OnPhotocellSampleReceived;
            photocell.WatchFaulted += OnPhotocellWatchFaulted;
            _photocellWatch = photocell;
            try
            {
                await photocell.StartAsync(TimeSpan.FromMilliseconds(_activeLightIntervalMs));
            }
            catch (Exception ex)
            {
                _photocellWatch = null;
                photocell.SampleReceived -= OnPhotocellSampleReceived;
                photocell.WatchFaulted -= OnPhotocellWatchFaulted;
                await photocell.DisposeAsync();
                PhotocellStatusDisplay = "شروع پایش فوتوسل ناموفق";
                Log("photocell watch start failed: " + ex.Message);
            }
#endif
        }
        catch (Exception ex)
        {
            await StopLightWatchAsync();
            LightSensorStatus = "شروع پایش ناموفق";
            Log("light watch start failed: " + ex.Message);
        }
    }

    private async Task StopLightWatchAsync()
    {
        var service = _lightWatch;
        var bridge = _lightWatchBridge;
        _lightWatch = null;
        _lightWatchBridge = null;
#if PHOTOCELL_EXPERIMENT
        var photocell = _photocellWatch;
        _photocellWatch = null;
#endif
        if (bridge is not null) bridge.StateChanged -= OnLightBridgeStateChanged;
#if PHOTOCELL_EXPERIMENT
        if (photocell is not null)
        {
            photocell.SampleReceived -= OnPhotocellSampleReceived;
            photocell.WatchFaulted -= OnPhotocellWatchFaulted;
            try { await photocell.DisposeAsync(); }
            catch (Exception ex) { Log("photocell watch stop: " + ex.Message); }
        }
#endif
        if (service is not null)
        {
            service.SampleReceived -= OnLightSampleReceived;
            service.WatchFaulted -= OnLightWatchFaulted;
            try { await service.DisposeAsync(); } catch (Exception ex) { Log("light watch stop: " + ex.Message); }
        }
        IsLightWatchRunning = false;
        if (IsLightCaptureRunning)
        {
            IsLightCaptureRunning = false;
            LightCaptureStatusText = "ثبت خودکار متوقف شد؛ پایش زنده متوقف است و داده‌های جمع‌شده حفظ شدند.";
        }
        UpdateLightFreshness();
    }

    private void OnLightBridgeStateChanged(object? sender, BridgeState state)
    {
        if (state == BridgeState.Connected) return;
        RunOnUi(async () =>
        {
            await StopLightWatchAsync();
            LightSensorStatus = "اتصال Pico قطع شد";
            Log("light watch stopped — board disconnected");
        });
    }

    private void OnLightWatchFaulted(Exception ex) => RunOnUi(() =>
    {
        LightSensorStatus = "خطای دریافت داده";
        Log("light watch: " + ex.Message);
    });

    private void OnLightSampleReceived(LightTelemetrySample sample) => RunOnUi(() => ApplyLightSample(sample));

#if PHOTOCELL_EXPERIMENT
    private void OnPhotocellSampleReceived(PhotocellTelemetrySample sample)
        => RunOnUi(() =>
        {
            ApplyPhotocellSample(sample);
            // Photocell telemetry arrives independently of the charted BH1750 pair.
            // Re-evaluate the same paired observation when a new vote is available.
            _lastClassifiedChartVersion = -1;
            ObserveCurrentLightState();
        });

    private void OnPhotocellWatchFaulted(Exception ex) => RunOnUi(() =>
    {
        PhotocellStatusDisplay = "خطای دریافت دادهٔ فوتوسل";
        Log("photocell watch: " + ex.Message);
    });

    private void ApplyPhotocellSample(PhotocellTelemetrySample sample)
    {
        _lastPhotocellTelemetry = sample;
        switch (sample.Status)
        {
            case PhotocellTelemetryStatus.Ok:
                PhotocellAdcDisplay = sample.AdcRaw?.ToString() ?? "—";
                PhotocellVoltageDisplay = sample.Millivolts is uint millivolts
                    ? $"{millivolts / 1000.0:0.000} V"
                    : "—";
                PhotocellAgeDisplay = sample.AgeMs is uint age ? $"{age} ms" : "—";
                PhotocellStatusDisplay = "نمونهٔ زندهٔ ADC · بدون تبدیل به Lux";
                Photocell2AdcDisplay = sample.AdcRaw2?.ToString() ?? "—";
                Photocell2VoltageDisplay = sample.Millivolts2 is uint millivolts2
                    ? $"{millivolts2 / 1000.0:0.000} V"
                    : "—";
                Photocell2AgeDisplay = sample.AgeMs2 is uint age2 ? $"{age2} ms" : "—";
                Photocell2StatusDisplay = sample.HasSecondSensorData
                    ? "نمونهٔ زندهٔ ADC · بدون تبدیل به Lux"
                    : "فریمور دادهٔ فوتوسل دوم را نمی‌فرستد";
                Photocell3AdcDisplay = sample.AdcRaw3?.ToString() ?? "—";
                Photocell3VoltageDisplay = sample.Millivolts3 is uint millivolts3
                    ? $"{millivolts3 / 1000.0:0.000} V"
                    : "—";
                Photocell3AgeDisplay = sample.AgeMs3 is uint age3 ? $"{age3} ms" : "—";
                Photocell3StatusDisplay = sample.HasThirdSensorData
                    ? "نمونهٔ زندهٔ ADC · بدون تبدیل به Lux"
                    : "فریمور دادهٔ فوتوسل سوم را نمی‌فرستد";
                break;
            case PhotocellTelemetryStatus.NoSample:
                PhotocellAdcDisplay = "—";
                PhotocellVoltageDisplay = "—";
                PhotocellAgeDisplay = "—";
                PhotocellStatusDisplay = "هنوز نمونهٔ ADC آماده نیست";
                Photocell2AdcDisplay = "—";
                Photocell2VoltageDisplay = "—";
                Photocell2AgeDisplay = "—";
                Photocell2StatusDisplay = "هنوز نمونهٔ ADC آماده نیست";
                Photocell3AdcDisplay = "—";
                Photocell3VoltageDisplay = "—";
                Photocell3AgeDisplay = "—";
                Photocell3StatusDisplay = "هنوز نمونهٔ ADC آماده نیست";
                break;
            case PhotocellTelemetryStatus.Unsupported:
                PhotocellAdcDisplay = "—";
                PhotocellVoltageDisplay = "—";
                PhotocellAgeDisplay = "—";
                PhotocellStatusDisplay = "فریمور PHOTO? را پشتیبانی نمی‌کند";
                Photocell2AdcDisplay = "—";
                Photocell2VoltageDisplay = "—";
                Photocell2AgeDisplay = "—";
                Photocell2StatusDisplay = "فریمور PHOTO? را پشتیبانی نمی‌کند";
                Photocell3AdcDisplay = "—";
                Photocell3VoltageDisplay = "—";
                Photocell3AgeDisplay = "—";
                Photocell3StatusDisplay = "فریمور PHOTO? را پشتیبانی نمی‌کند";
                break;
        }
        NotifyPhotocellThresholdPreviewChanged();
    }

    private IReadOnlyList<ushort?> GetFreshCoherentPhotocellReadings(DateTimeOffset now)
    {
        var missing = new ushort?[] { null, null, null };
        var sample = _lastPhotocellTelemetry;
        if (sample is null || sample.Status != PhotocellTelemetryStatus.Ok)
            return missing;

        var raw = new[] { sample.AdcRaw, sample.AdcRaw2, sample.AdcRaw3 };
        var reportedAges = new[] { sample.AgeMs, sample.AgeMs2, sample.AgeMs3 };
        var ages = new uint[3];
        var valid = new bool[3];
        var elapsed = Math.Max(0, (now - sample.ReceivedAt).TotalMilliseconds);
        var elapsedMs = (uint)Math.Min(uint.MaxValue, Math.Floor(elapsed));
        for (var channel = 0; channel < 3; channel++)
        {
            if (raw[channel] is not ushort adc || adc > 4095
                || reportedAges[channel] is not uint reportedAge)
                continue;
            var age = (ulong)reportedAge + elapsedMs;
            if (age > 1000)
                continue;
            ages[channel] = (uint)age;
            valid[channel] = true;
        }

        // Match Guard's best-coherent-subset rule: maximize channel count, then
        // minimize age span, then prefer the freshest oldest channel.
        byte bestMask = 0;
        var bestCount = 0;
        var bestSpan = uint.MaxValue;
        var bestOldest = uint.MaxValue;
        for (byte subset = 1; subset < 8; subset++)
        {
            var count = 0;
            var newest = uint.MaxValue;
            var oldest = 0u;
            var available = true;
            for (var channel = 0; channel < 3; channel++)
            {
                if ((subset & (1 << channel)) == 0) continue;
                if (!valid[channel])
                {
                    available = false;
                    break;
                }
                count++;
                newest = Math.Min(newest, ages[channel]);
                oldest = Math.Max(oldest, ages[channel]);
            }
            if (!available) continue;
            var span = oldest - newest;
            if (span > 250) continue;
            if (count > bestCount
                || (count == bestCount && span < bestSpan)
                || (count == bestCount && span == bestSpan && oldest < bestOldest))
            {
                bestMask = subset;
                bestCount = count;
                bestSpan = span;
                bestOldest = oldest;
            }
        }

        var coherent = new ushort?[3];
        for (var channel = 0; channel < 3; channel++)
            if ((bestMask & (1 << channel)) != 0)
                coherent[channel] = raw[channel];
        return coherent;
    }
#endif

    private void ApplyLightSample(LightTelemetrySample sample)
    {
        if (IsLightCaptureRunning)
        {
            var sensor1Status = sample.Status switch
            {
                LightTelemetryStatus.Ok => "ok",
                LightTelemetryStatus.NoSensor => "missing",
                LightTelemetryStatus.I2cError => "i2c_error",
                LightTelemetryStatus.Busy => "busy",
                _ => "unknown",
            };
            var sensor2Status = sample.HasDualSensorData ? sample.Sensor2Status ?? "unknown" : "unsupported";
            _lightCaptureRecords.Add(new LightTelemetryCaptureRecord(
                _activeLightCaptureLabel, sample.ReceivedAt, sample.Lux, sensor1Status, sample.Age1Ms,
                sample.HasDualSensorData ? sample.Lux2 : null, sensor2Status,
                sample.HasDualSensorData ? sample.Age2Ms : null));
            OnPropertyChanged(nameof(LightCaptureCountDisplay));
            if (_lightCaptureRecords.Count >= MaxLightCaptureRecords)
            {
                IsLightCaptureRunning = false;
                LightCaptureStatusText = "به سقف ۱۰۰٬۰۰۰ نمونه رسید؛ ثبت متوقف شد و داده‌ها حفظ شدند.";
            }
        }
        LastLightSampleText = sample.ReceivedAt.ToLocalTime().ToString("HH:mm:ss.fff");
        ApplyDualSensorSample(sample);
        switch (sample.Status)
        {
            case LightTelemetryStatus.Ok when sample.Lux is double lux:
                LightSensorStatus = "سنسور سالم";
                LightSensorMode = sample.Mode ?? "—";
                _lastSuccessfulLightAt = sample.ReceivedAt;
                _lightMedianWindow.Enqueue(lux);
                while (_lightMedianWindow.Count > 5) _lightMedianWindow.Dequeue();
                CurrentLux = Median(_lightMedianWindow);
                _lightHistory.Enqueue((sample.ReceivedAt, lux));
                TrimLightHistory(sample.ReceivedAt);
                RefreshLightStatistics();
                LightChartVersion++;
                break;
            case LightTelemetryStatus.NoSensor:
                LightSensorStatus = "سنسور BH1750 پیدا نشد";
                LightSensorMode = "—";
                break;
            case LightTelemetryStatus.I2cError:
                LightSensorStatus = "خطای I2C سنسور";
                break;
            case LightTelemetryStatus.Busy:
                LightSensorStatus = "برد مشغول اجرای فرمان است";
                break;
        }
        UpdateLightFreshness();
    }

    private void ApplyDualSensorSample(LightTelemetrySample sample)
    {
        if (!sample.HasDualSensorData)
        {
            _light2MedianWindow.Clear();
            CurrentLux2 = null;
            LightSensor1SampleAgeDisplay = "—";
            LightSensor2SampleAgeDisplay = "—";
            LightSensor2StatusDisplay = "فریمور تک‌سنسوره است؛ LUX2? پشتیبانی نمی‌شود";
            return;
        }

        if (sample.Status != LightTelemetryStatus.Ok)
        {
            _light2MedianWindow.Clear();
            CurrentLux2 = null;
            LightSensor1SampleAgeDisplay = "—";
            LightSensor2SampleAgeDisplay = "—";
            LightSensor2StatusDisplay = sample.Status == LightTelemetryStatus.NoSensor
                ? "سنسور اول پیدا نشد"
                : "خوانش جفت سنسورها ناموفق";
            return;
        }

        LightSensor1SampleAgeDisplay = sample.Age1Ms is uint age1 ? $"{age1} ms" : "—";
        LightSensor2SampleAgeDisplay = sample.Age2Ms is uint age2 ? $"{age2} ms" : "—";
        LightSensor2StatusDisplay = sample.Sensor2Status switch
        {
            "ok" => "سالم",
            "warming" => "در حال آماده‌شدن",
            "missing" => "پیدا نشد",
            _ => "وضعیت نامشخص",
        };

        if (sample.Sensor2Status == "ok" && sample.Lux2 is double lux2)
        {
            _light2MedianWindow.Enqueue(lux2);
            while (_light2MedianWindow.Count > 5) _light2MedianWindow.Dequeue();
            CurrentLux2 = Median(_light2MedianWindow);
        }
        else
        {
            _light2MedianWindow.Clear();
            CurrentLux2 = null;
        }
    }

    private void EnsureLightFreshnessTimer()
    {
        _lightFreshnessTimer ??= new System.Windows.Threading.DispatcherTimer
        {
            Interval = TimeSpan.FromMilliseconds(500),
        };
        _lightFreshnessTimer.Tick -= OnLightFreshnessTick;
        _lightFreshnessTimer.Tick += OnLightFreshnessTick;
        _lightFreshnessTimer.Start();
    }

    private void OnLightFreshnessTick(object? sender, EventArgs e)
    {
        if (_lightWatch is { IsRunning: false } && IsLightWatchRunning)
        {
            IsLightWatchRunning = false;
            LightSensorStatus = Connection == ConnectionState.Connected ? "پایش متوقف شد" : "اتصال Pico قطع شد";
            if (IsLightCaptureRunning)
            {
                IsLightCaptureRunning = false;
                LightCaptureStatusText = "ثبت متوقف شد چون پایش زنده پایان یافت؛ نمونه‌های جمع‌شده حفظ شدند.";
            }
        }
        UpdateLightFreshness();
    }

    private void UpdateLightFreshness()
    {
        if (_lastSuccessfulLightAt is not DateTimeOffset last)
        {
            LightFreshnessText = "بدون نمونه معتبر";
            return;
        }
        var age = DateTimeOffset.UtcNow - last.ToUniversalTime();
        var threshold = LightWatchService.GetStaleThreshold(TimeSpan.FromMilliseconds(_activeLightIntervalMs));
        LightFreshnessText = age > threshold
            ? $"داده قدیمی · {age.TotalSeconds:0.0} ثانیه"
            : $"به‌روز · {age.TotalSeconds:0.0} ثانیه قبل";
    }

    private void TrimLightHistory(DateTimeOffset now)
    {
        var cutoff = now - TimeSpan.FromSeconds(60);
        while (_lightHistory.Count > 0 && (_lightHistory.Peek().At < cutoff || _lightHistory.Count > 600))
            _lightHistory.Dequeue();
    }

    private void RefreshLightStatistics()
    {
        if (_lightHistory.Count == 0)
        {
            LightMinimum = LightMaximum = LightAverage = null;
            return;
        }
        LightMinimum = _lightHistory.Min(x => x.Lux);
        LightMaximum = _lightHistory.Max(x => x.Lux);
        LightAverage = _lightHistory.Average(x => x.Lux);
        OnPropertyChanged(nameof(LightSpreadDisplay));
    }

    public IReadOnlyList<double> GetLightChartLuxSnapshot() => _lightHistory.Select(x => x.Lux).ToArray();

    private static double Median(IEnumerable<double> values)
    {
        var ordered = values.OrderBy(x => x).ToArray();
        if (ordered.Length == 0) return 0;
        var middle = ordered.Length / 2;
        return ordered.Length % 2 == 0 ? (ordered[middle - 1] + ordered[middle]) / 2 : ordered[middle];
    }

    private static void RunOnUi(Action action)
    {
        var dispatcher = System.Windows.Application.Current?.Dispatcher;
        if (dispatcher is not null && !dispatcher.CheckAccess()) dispatcher.BeginInvoke(action);
        else action();
    }

    private static void RunOnUi(Func<Task> action)
    {
        var dispatcher = System.Windows.Application.Current?.Dispatcher;
        if (dispatcher is not null && !dispatcher.CheckAccess()) dispatcher.BeginInvoke(action);
        else _ = action();
    }
}
