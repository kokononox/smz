using System.IO;
using System.Windows;
using Ams.UI.Services;
using CommunityToolkit.Mvvm.Input;

namespace Ams.UI.ViewModels;

public partial class MainViewModel
{
    [RelayCommand]
    private async Task ExportNativeUf2()
    {
        var templateDialog = new Microsoft.Win32.OpenFileDialog
        {
            Filter = "Native ABVM UF2 template (*.uf2)|*.uf2",
            Title = "قالب UF2 از بستهٔ Alpha Soft-Stop را انتخاب کن (نه فایل نهایی)",
            CheckFileExists = true,
        };
        var bundledTemplates = Path.Combine(AppContext.BaseDirectory, "native-runtime");
        if (Directory.Exists(bundledTemplates)) templateDialog.InitialDirectory = bundledTemplates;
        if (templateDialog.ShowDialog() != true) return;

        var projectName = string.IsNullOrWhiteSpace(_currentFile)
            ? "ClassroomProject"
            : Path.GetFileNameWithoutExtension(_currentFile);
        var identity = Path.GetFileNameWithoutExtension(templateDialog.FileName);
        var outputDialog = new Microsoft.Win32.SaveFileDialog
        {
            Filter = "Raspberry Pi Pico firmware (*.uf2)|*.uf2",
            FileName = $"{projectName}-{identity}.uf2",
            Title = "ذخیرهٔ Native UF2 پروژهٔ فعلی",
            AddExtension = true,
            DefaultExt = ".uf2",
        };
        if (outputDialog.ShowDialog() != true) return;

        try
        {
            var outputPath = Path.GetFullPath(outputDialog.FileName);
            var workspace = CapturePipelineWorkspaceForExport();
            var result = await NativeUf2Exporter.ExportAsync(
                templateDialog.FileName, outputPath, workspace, _settings);
            Log($"native UF2 export: {Path.GetFileName(outputPath)}; "
                + $"template={result.FirmwareTemplateCode}; "
                + $"source={result.FirmwareSourceCommit}; "
                + $"program={result.ProgramBytes} bytes; "
                + $"program-sha256={result.ProgramSha256}; "
                + $"firmware-sha256={result.FirmwareSha256}");
            if (!string.IsNullOrWhiteSpace(result.CompilerSummary))
                Log("native ABP compiler: " + result.CompilerSummary);
            if (!string.IsNullOrWhiteSpace(result.PatcherSummary))
                Log("native UF2 patcher: " + result.PatcherSummary);
            MessageBox.Show(
                $"Native UF2 پروژه ساخته شد.\n\nفایل: {outputPath}\n\n"
                + $"قالب فریمور: {result.FirmwareTemplateCode}\n"
                + $"کد منبع: {result.FirmwareSourceCommit[..7]}\n"
                + $"حجم برنامهٔ ABP: {result.ProgramBytes:N0} bytes\n"
                + $"SHA-256 برنامه: {result.ProgramSha256}\n"
                + $"SHA-256 فایل UF2 نهایی: {result.FirmwareSha256}",
                "Export Native UF2", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex)
        {
            Log("native UF2 export failed: " + ex.Message);
            MessageBox.Show("ساخت Native UF2 پروژه ناموفق بود:\n" + ex.Message,
                "Export Native UF2", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }
}
