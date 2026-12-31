using System.Collections.ObjectModel;
using System.IO;
using System.Text.Json;
using Ams.UI.Models;
using Ams.UI.Services;
using CommunityToolkit.Mvvm.Input;

namespace Ams.UI.ViewModels;

public partial class MainViewModel
{
    private PipelineWorkspace _pipelineWorkspace = new();
    private PipelineTabDocument? _activePipelineTab;
    private bool _pipelineInitialized;
    private bool _pipelineLoadInProgress;
    private bool _pipelineSyncAttached;
    // UI-only accordion memory.  The script tree is cloned when tabs change, so
    // StepNode references cannot be used across tabs.  Stable index paths keep
    // each tab's open/closed state for the lifetime of the editor session.
    private readonly Dictionary<(PipelineMacroBank Bank, PipelineKind Kind), HashSet<string>> _collapsedPathsByTab = new();
    private PipelineMacroBank _pipelineBank = PipelineMacroBank.Day;

    private void CaptureProjectLightProfiles()
        => _pipelineWorkspace.LightStateProfiles = LightStateProfiles
            .Select(profile => profile.Copy()).ToList();

    private void ApplyProjectLightProfiles()
    {
        if (_pipelineWorkspace.LightStateProfiles is not { } profiles) return;
        var normalized = PrepareLightProfilesForBuild(
            LightStateProfileStore.Normalize(profiles.Select(profile => profile.Copy())));
        var separation = DualLightCalibration.Validate(normalized);
        if (!separation.IsValid)
            throw new InvalidDataException(DualLightCalibration.DescribeConflicts(separation));
        LightStateProfiles.Clear();
        foreach (var profile in normalized) LightStateProfiles.Add(profile.Copy());
        _lightStateClassifier = new LightStateClassifier(LightStateProfiles);
        _lastClassifiedChartVersion = -1;
        RefreshLightGateDiagnosticProfiles();
        RefreshLightProfileWarnings();
        LightProfileSaveStatus = "چیدمان و کالیبراسیون نور از فایل پروژه بارگذاری شدند.";
        OnPropertyChanged(nameof(LightStateProfiles));
    }

    // Splash is a legacy storage route only. Catch actions now live visibly
    // under the explicit Wait For Sound step in Game.
    public IReadOnlyList<PipelineTabDocument> PipelineTabs
        => _pipelineWorkspace.GetTabsForBank(_pipelineBank)
            .Where(x => x.Kind != PipelineKind.Splash).ToList();
    public PipelineMacroBank ActivePipelineBank => _pipelineBank;
    public PipelineTabDocument? ActivePipelineTab => _activePipelineTab;
    public string ActivePipelineTitle => _activePipelineTab?.Title ?? "Desktop";
    public bool IsLaunchPipeline => _activePipelineTab?.Kind == PipelineKind.Launch;
    public bool IsMainPipeline => _activePipelineTab?.Kind == PipelineKind.Main;

    private static bool StopLegacyExportUntilBanksSupported()
    {
        System.Windows.MessageBox.Show(PipelineWorkspace.MacroBankExportBlockedMessage,
            "Single-bank export blocked", System.Windows.MessageBoxButton.OK,
            System.Windows.MessageBoxImage.Warning);
        return true;
    }

    /// <summary>Selects the operational route bank; shared routes retain the same document.</summary>
    public void SelectPipelineBank(PipelineMacroBank bank)
    {
        if (bank == _pipelineBank || IsRunning) return;
        InitializePipelineTabs();
        CaptureCollapsedPaths();
        CaptureActivePipeline();
        var sharedRouteActive = _activePipelineTab is not null
            && PipelineWorkspace.IsSharedRoute(_activePipelineTab.Kind);
        _pipelineBank = bank;
        if (!sharedRouteActive && _activePipelineTab is not null)
        {
            _activePipelineTab = _pipelineWorkspace.GetTab(_activePipelineTab.Kind, bank);
            LoadActivePipeline();
        }
        OnPropertyChanged(nameof(ActivePipelineBank));
        OnPropertyChanged(nameof(PipelineTabs));
        if (!sharedRouteActive)
        {
            OnPropertyChanged(nameof(ActivePipelineTab));
            OnPropertyChanged(nameof(ActivePipelineTitle));
            OnPropertyChanged(nameof(IsLaunchPipeline));
            OnPropertyChanged(nameof(IsMainPipeline));
        }
    }

    public void InitializePipelineTabs()
    {
        if (_pipelineInitialized) return;
        _pipelineInitialized = true;
        var main = _pipelineWorkspace[PipelineKind.Main];
        CopyTree(Steps, main.Steps);
        _activePipelineTab = main;
        AttachPipelineStepSync();
        _collapsed.Clear();
        RestoreCollapsedPathsOrApplyDefault();
        Renumber();
        OnPropertyChanged(nameof(PipelineTabs));
        OnPropertyChanged(nameof(ActivePipelineTab));
        OnPropertyChanged(nameof(ActivePipelineTitle));
        OnPropertyChanged(nameof(IsLaunchPipeline));
        OnPropertyChanged(nameof(IsMainPipeline));
        Log("pipeline tabs initialized: " + PipelineCounts());
    }

    [RelayCommand]
    private void SwitchPipeline(PipelineTabDocument? tab)
    {
        if (tab is null || ReferenceEquals(tab, _activePipelineTab) || IsRunning) return;
        InitializePipelineTabs();
        CaptureCollapsedPaths();
        CaptureActivePipeline();
        _activePipelineTab = tab;
        LoadActivePipeline();
        OnPropertyChanged(nameof(ActivePipelineTab));
        OnPropertyChanged(nameof(ActivePipelineTitle));
        OnPropertyChanged(nameof(IsLaunchPipeline));
        OnPropertyChanged(nameof(IsMainPipeline));
        Log("pipeline tab: " + tab.Title + " — visible roots=" + Steps.Count + ", total=" + CountAll(Steps));
    }

    internal PipelineWorkspace CapturePipelineWorkspaceForExport()
    {
        InitializePipelineTabs();
        CaptureActivePipeline();
        CaptureProjectLightProfiles();
        return _pipelineWorkspace;
    }

    private void CaptureActivePipeline()
    {
        if (_activePipelineTab is null) return;
        CopyTree(Steps, _activePipelineTab.Steps);
        _activePipelineTab.IsDirty |= _dirty;
    }

    private void AttachPipelineStepSync()
    {
        if (_pipelineSyncAttached) return;
        _pipelineSyncAttached = true;
        Steps.CollectionChanged += PipelineSteps_CollectionChanged;
    }

    private void PipelineSteps_CollectionChanged(object? sender, System.Collections.Specialized.NotifyCollectionChangedEventArgs e)
    {
        if (!_pipelineInitialized || _pipelineLoadInProgress || _activePipelineTab is null) return;
        // Keep the tab document current as soon as a root-level edit happens. Save still
        // performs a full capture so nested edits and property changes are included too.
        CopyTree(Steps, _activePipelineTab.Steps);
        _activePipelineTab.IsDirty = true;
        OnPropertyChanged(nameof(ShiftScheduleSummary));
    }

    private void LoadActivePipeline()
    {
        _pipelineLoadInProgress = true;
        try
        {
            Steps.Clear();
            if (_activePipelineTab is not null) CopyTree(_activePipelineTab.Steps, Steps);
            SelectedNodes = new();
            SelectedNode = null;
            _collapsed.Clear();
            RestoreCollapsedPathsOrApplyDefault();
            _undo.Clear();
            _redo.Clear();
            Renumber();
        }
        finally
        {
            _pipelineLoadInProgress = false;
        }
        OnPropertyChanged(nameof(ShiftScheduleSummary));
    }

    private void CaptureCollapsedPaths()
    {
        if (_activePipelineTab is null) return;
        var paths = new HashSet<string>(StringComparer.Ordinal);
        Walk(Steps, "", (node, path) =>
        {
            if (_collapsed.Contains(node)) paths.Add(path);
        });
        _collapsedPathsByTab[ActiveCollapseKey()] = paths;
    }

    private void RestoreCollapsedPathsOrApplyDefault()
    {
        if (_activePipelineTab is null) return;
        var hasMemory = _collapsedPathsByTab.TryGetValue(ActiveCollapseKey(), out var paths);
        Walk(Steps, "", (node, path) =>
        {
            // Closed is the normal first-visit state.  Afterwards the exact
            // per-tab state is restored until the application is closed.
            if ((hasMemory && paths!.Contains(path)) || (!hasMemory && IsAccordionContainer(node)))
                _collapsed.Add(node);
        });
    }

    private static bool IsAccordionContainer(StepNode node)
        => node.Children.Count > 0
           || node.Type is "forLoop" or "randomPackage" or "parallelGroup"
           || (node.Type is "findImage" or "waitForSound" or "waitForLight"
               && PropEx.GetBool(node.Props, "insertIfElse"));

    private (PipelineMacroBank Bank, PipelineKind Kind) ActiveCollapseKey()
        => (_activePipelineTab is not null
            && PipelineWorkspace.IsSharedRoute(_activePipelineTab.Kind)
                ? PipelineMacroBank.Day
                : _pipelineBank,
            _activePipelineTab?.Kind ?? PipelineKind.Desktop);

    private static void Walk(IEnumerable<StepNode> nodes, string prefix,
        Action<StepNode, string> visitor)
    {
        var index = 0;
        foreach (var node in nodes)
        {
            var path = string.IsNullOrEmpty(prefix) ? index.ToString() : prefix + "." + index;
            visitor(node, path);
            Walk(node.Children, path, visitor);
            index++;
        }
    }

    private static void CopyTree(IEnumerable<StepNode> source, ICollection<StepNode> destination)
    {
        destination.Clear();
        foreach (var node in StepTreeSerializer.Restore(StepTreeSerializer.Snapshot(source)))
            destination.Add(node);
    }

    private string PipelineCounts()
        => "Day: " + string.Join(", ", _pipelineWorkspace.Tabs.Select(tab =>
            $"{tab.Kind}={{roots:{tab.Steps.Count},total:{CountAll(tab.Steps)}}}"))
           + " | Night: " + string.Join(", ", _pipelineWorkspace.NightTabs.Select(tab =>
            $"{tab.Kind}={{roots:{tab.Steps.Count},total:{CountAll(tab.Steps)}}}"));

    [RelayCommand]
    private void NewPipelineWorkspace()
    {
        if (!ConfirmDiscard()) return;
        InitializePipelineTabs();
        _pipelineWorkspace = new PipelineWorkspace();
        OnPropertyChanged(nameof(PhotocellDisconnectThresholdAdc));
        NotifyNativeLightTriggerBindings();
        _pipelineBank = PipelineMacroBank.Day;
        CaptureProjectLightProfiles();
        _collapsedPathsByTab.Clear();
        _pipelineWorkspace.EnsureDcDefaults();
        _activePipelineTab = _pipelineWorkspace[PipelineKind.Main];
        _currentFile = null;
        _dirty = false;
        LoadActivePipeline();
        OnPropertyChanged(nameof(PipelineTabs));
        OnPropertyChanged(nameof(ActivePipelineBank));
        OnPropertyChanged(nameof(ActivePipelineTab));
        OnPropertyChanged(nameof(ActivePipelineTitle));
        OnPropertyChanged(nameof(IsLaunchPipeline));
        OnPropertyChanged(nameof(IsMainPipeline));
        NotifySoundProfilesChanged();
        OnPropertyChanged(nameof(GameBuffs));
        OnPropertyChanged(nameof(GameMouseFatigueMinutes));
        RefreshShiftScheduleBindings();
        NotifyHumanMouseProfileChanged();
        NotifyDisplayProfileChanged();
        UpdateFileText();
        Log("new pipeline workspace: " + PipelineCounts());
    }

    [RelayCommand]
    private void OpenPipelineWorkspace()
    {
        if (!ConfirmDiscard()) return;
        InitializePipelineTabs();
        var targetKind = _activePipelineTab?.Kind ?? PipelineKind.Main;
        var dialog = new Microsoft.Win32.OpenFileDialog { Filter = "AMS pipeline (*.amsj)|*.amsj" };
        if (dialog.ShowDialog() != true) return;
        try
        {
            var json = File.ReadAllText(dialog.FileName);
            try { _pipelineWorkspace = PipelineWorkspaceSerializer.Deserialize(json); }
            catch (Exception ex) when (ex is InvalidDataException or JsonException)
            {
                // A malformed/unsupported multi-tab envelope must not be mistaken for an
                // old single-script file and silently opened as an empty workspace.
                if (HasPipelineEnvelope(json)) throw;
                var legacySteps = DocumentService.Load(dialog.FileName, out var legacyLightProfiles);
                _pipelineWorkspace = PipelineWorkspace.FromLegacy(legacySteps, targetKind);
                _pipelineWorkspace.LightStateProfiles = legacyLightProfiles;
            }
            _pipelineBank = PipelineMacroBank.Day;
            OnPropertyChanged(nameof(PhotocellDisconnectThresholdAdc));
            NotifyNativeLightTriggerBindings();
            ApplyProjectLightProfiles();
            _collapsedPathsByTab.Clear();
            _activePipelineTab = _pipelineWorkspace[targetKind];
            _currentFile = dialog.FileName;
            _dirty = false;
            LoadActivePipeline();
            foreach (var tab in _pipelineWorkspace.AllTabs()) tab.IsDirty = false;
            OnPropertyChanged(nameof(PipelineTabs));
            OnPropertyChanged(nameof(ActivePipelineBank));
            OnPropertyChanged(nameof(ActivePipelineTab));
            OnPropertyChanged(nameof(ActivePipelineTitle));
            OnPropertyChanged(nameof(IsLaunchPipeline));
        OnPropertyChanged(nameof(IsMainPipeline));
            NotifySoundProfilesChanged();
            OnPropertyChanged(nameof(GameBuffs));
        OnPropertyChanged(nameof(GameMouseFatigueMinutes));
        RefreshShiftScheduleBindings();
        NotifyHumanMouseProfileChanged();
            NotifyDisplayProfileChanged();
            UpdateFileText();
            Log("pipeline workspace opened in " + targetKind + ": " + dialog.FileName + " — " + PipelineCounts());
        }
        catch (Exception ex)
        {
            System.Windows.MessageBox.Show("بازکردن Pipeline ناموفق بود: " + ex.Message,
                "Open Pipeline", System.Windows.MessageBoxButton.OK, System.Windows.MessageBoxImage.Error);
        }
    }

    private static bool HasPipelineEnvelope(string json)
    {
        using var document = JsonDocument.Parse(json, new JsonDocumentOptions
        {
            AllowTrailingCommas = true,
            CommentHandling = JsonCommentHandling.Skip,
        });
        var root = document.RootElement;
        return root.ValueKind == JsonValueKind.Object
            && root.EnumerateObject().Any(property =>
                string.Equals(property.Name, "pipelines", StringComparison.OrdinalIgnoreCase));
    }

    [RelayCommand]
    private void SavePipelineWorkspace() => SavePipelineWorkspaceCore(false);

    [RelayCommand]
    private void SavePipelineWorkspaceAs() => SavePipelineWorkspaceCore(true);

    private void SavePipelineWorkspaceCore(bool saveAs)
    {
        InitializePipelineTabs();
        CaptureActivePipeline();
        CaptureProjectLightProfiles();
        Log("pipeline save snapshot: " + PipelineCounts());
        var path = _currentFile;
        if (saveAs || string.IsNullOrWhiteSpace(path))
        {
            var dialog = new Microsoft.Win32.SaveFileDialog
            {
                Filter = "AMS pipeline (*.amsj)|*.amsj",
                FileName = "autocycle.amsj",
            };
            if (dialog.ShowDialog() != true) return;
            path = dialog.FileName;
        }
        try
        {
            File.WriteAllText(path!, PipelineWorkspaceSerializer.Serialize(_pipelineWorkspace));
            _currentFile = path;
            _dirty = false;
            foreach (var tab in _pipelineWorkspace.AllTabs()) tab.IsDirty = false;
            UpdateFileText();
            Log("pipeline workspace saved: " + path + " — " + PipelineCounts());
        }
        catch (Exception ex)
        {
            System.Windows.MessageBox.Show("ذخیره‌ی Pipeline ناموفق بود: " + ex.Message,
                "Save Pipeline", System.Windows.MessageBoxButton.OK, System.Windows.MessageBoxImage.Error);
        }
    }
}
