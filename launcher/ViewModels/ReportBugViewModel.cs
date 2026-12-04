using System.Diagnostics;
using System.Text;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ConkerLauncher.Services;

namespace ConkerLauncher.ViewModels;

/// <summary>
/// The Files tab's Report Bug pop-up (to-do 12d, SPEC 9.2 "Launcher"): for a crash noticed later; on native
/// Linux also the window of a crash that just happened (<see cref="OpenAfterCrash"/>).
/// The zip is the game's own: <c>conker.exe --bug-report --desc-file</c>, run hidden, prints its
/// path, the prefilled GitHub page and the issue's text.
/// </summary>
public sealed partial class ReportBugViewModel(GameFolder folder, IFilePicker window) : ObservableObject
{
    private string? zipPath, issueUrl, issueText;

    public enum ReportStage
    {
        Edit,
        Working,
        Done,
        Failed,
    }

    [ObservableProperty]
    public partial bool IsOpen { get; set; }

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsEdit), nameof(IsWorking), nameof(IsDone), nameof(IsFailed))]
    public partial ReportStage Stage { get; set; }

    public bool IsEdit => Stage == ReportStage.Edit;

    public bool IsWorking => Stage == ReportStage.Working;

    public bool IsDone => Stage == ReportStage.Done;

    public bool IsFailed => Stage == ReportStage.Failed;

    /// <summary>Kept after Cancel; emptied once a report was made (as in the game's window).</summary>
    [ObservableProperty]
    public partial string Description { get; set; } = "";

    [ObservableProperty]
    public partial bool IncludeSaves { get; set; } = true;

    /// <summary>Done: "Report saved: name". Failed: why.</summary>
    [ObservableProperty]
    public partial string? ResultText { get; set; }

    /// <summary>What the last button did.</summary>
    [ObservableProperty]
    public partial string? Note { get; set; }

    /// <summary>
    /// What the zip holds (English, as the whole pop-up). Native Linux (user 2026-12-01): the game's report
    /// names the Linux distribution, the desktop session, the graphics card's ids and driver and the processor
    /// (src/bug_report.c), and hides the login name and the home folder's name in every text file.
    /// </summary>
    public static string ZipNote => OperatingSystem.IsWindows()
        ? "Makes a .zip to attach to a GitHub issue: the game's last logs, its settings, the saves when ticked and the PC's details (Windows, graphics card, processor). The Windows user name is left out."
        : "Makes a .zip to attach to a GitHub issue: the game's last logs, its settings, the saves when ticked and the PC's details (Linux distribution and desktop, graphics card, processor). Your Linux user name is left out.";

    /// <summary>
    /// Started by the crashed game (native Linux, N3.11 step 2: <c>--report-crash</c>): the pop-up asks as Windows'
    /// crash window does (src/bug_report_win.c), and the zip's report.txt says "after a crash".
    /// </summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Prompt))]
    public partial bool AfterCrash { get; private set; }

    /// <summary>
    /// Started by the frozen game (native Linux, session 13: <c>--report-freeze</c>): as <see cref="AfterCrash"/>,
    /// in the words of Windows' freeze window, and report.txt says "in a freeze".
    /// </summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Prompt))]
    public partial bool AfterFreeze { get; private set; }

    /// <summary>The line above the description (English, as the whole pop-up).</summary>
    public string Prompt => AfterFreeze
        ? "Conker stopped drawing new pictures. What were you doing when it happened? (optional)"
        : AfterCrash
        ? "Conker crashed. What were you doing when it happened? (optional)"
        : "What went wrong, and what were you doing? (optional)";

    /// <summary>The pop-up for a crash (or, <paramref name="freeze"/>, a freeze) that just happened.</summary>
    public void OpenAfterCrash(bool freeze = false)
    {
        AfterFreeze = freeze;
        AfterCrash = !freeze;
        Open();
    }

    [RelayCommand]
    private void Open()
    {
        if (Stage != ReportStage.Working)
        {
            if (Stage == ReportStage.Done)
            {
                Description = "";
            }

            Stage = ReportStage.Edit;
        }

        IncludeSaves = true;
        Note = null;
        IsOpen = true;
    }

    [RelayCommand]
    private void Close() => IsOpen = false;

    [RelayCommand]
    private void Back() => Stage = ReportStage.Edit;

    [RelayCommand]
    private async Task CreateAsync()
    {
        Stage = ReportStage.Working;
        string descFile = Path.Combine(Path.GetTempPath(), $"conker_report_{Environment.ProcessId}.txt");
        try
        {
            await File.WriteAllTextAsync(descFile, Description, new UTF8Encoding(false));
            (zipPath, issueUrl, issueText) = await RunGameAsync(descFile);
            ResultText = $"Report saved: {Path.GetFileName(zipPath)}";
            Stage = ReportStage.Done;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or OperationCanceledException
                                       or System.ComponentModel.Win32Exception)
        {
            ResultText = $"The report could not be made: {e.Message}";
            Stage = ReportStage.Failed;
        }
        finally
        {
            try
            {
                File.Delete(descFile);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                // In the temp folder; nothing more to do.
            }
        }
    }

    /// <summary>The zip's path, the issue page and its text: conker.exe's three-part stdout.</summary>
    private async Task<(string Zip, string? Url, string? Text)> RunGameAsync(string descFile)
    {
        if (!File.Exists(folder.GameExe))
        {
            throw new IOException($"{GameFolder.ExeName} is missing from the launcher's folder.");
        }

        var start = new ProcessStartInfo(folder.GameExe)
        {
            WorkingDirectory = folder.Root,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
        };
        start.ArgumentList.Add("--bug-report");
        start.ArgumentList.Add("--save-dir");
        start.ArgumentList.Add(SaveFolder.Root);
        start.ArgumentList.Add("--desc-file");
        start.ArgumentList.Add(descFile);
        if (!IncludeSaves)
        {
            start.ArgumentList.Add("--no-saves");
        }

        if (AfterCrash)
        {
            start.ArgumentList.Add("--after-crash");
        }
        else if (AfterFreeze)
        {
            start.ArgumentList.Add("--after-freeze");
        }

        using Process process = OwnProcesses.Start(start) ?? throw new IOException($"{GameFolder.ExeName} didn't start.");
        string output, errors;
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(60));
            Task<string> o = process.StandardOutput.ReadToEndAsync(timeout.Token);
            Task<string> e = process.StandardError.ReadToEndAsync(timeout.Token);
            await process.WaitForExitAsync(timeout.Token);
            output = await o;
            errors = await e;
        }
        finally
        {
            OwnProcesses.Forget(process);
        }

        if (process.ExitCode != 0)
        {
            string why = errors.Split('\n').FirstOrDefault(l => l.StartsWith("Report Bug: ", StringComparison.Ordinal))
                ?.Replace("Report Bug: ", "", StringComparison.Ordinal).Trim() ?? $"{GameFolder.ExeName} ended with {process.ExitCode}.";
            throw new IOException(why);
        }

        string[] parts = output.Split('\n', 3);
        string zip = parts[0].TrimEnd('\r');
        // Native Linux (N3.12): the game joins its folders with a backslash ("userdata\reports\..."); a folder here.
        if (!OperatingSystem.IsWindows())
        {
            zip = zip.Replace('\\', '/');
        }

        if (zip.Length == 0)
        {
            throw new IOException($"{GameFolder.ExeName} gave no report.");
        }

        return (zip, parts.Length > 1 ? parts[1].TrimEnd('\r') : null, parts.Length > 2 ? parts[2] : null);
    }

    /// <summary>Explorer with the zip selected.</summary>
    [RelayCommand]
    private void OpenFolder()
    {
        if (zipPath is null)
        {
            return;
        }

        try
        {
            if (!OperatingSystem.IsWindows())
            {
                // Native Linux (N3.12): xdg-open has no "select"; the zip's folder opens.
                LinuxDesktop.Open(Path.GetDirectoryName(zipPath) ?? zipPath);
                return;
            }

            Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{zipPath}\"") { UseShellExecute = false })?.Dispose();
        }
        catch (System.ComponentModel.Win32Exception e)
        {
            Note = $"The folder could not be opened: {e.Message}";
        }
    }

    /// <summary>The text on the clipboard first (for a page that comes up empty), then the page.</summary>
    [RelayCommand]
    private async Task OpenIssueAsync()
    {
        if (issueUrl is not { Length: > 0 })
        {
            Note = "The issue page could not be opened.";
            return;
        }

        if (issueText is not null)
        {
            await window.CopyTextAsync(issueText);
        }

        try
        {
            if (!OperatingSystem.IsWindows())
            {
                LinuxDesktop.Open(issueUrl);   // native Linux (N3.12): the desktop's browser
            }
            else
            {
                Process.Start(new ProcessStartInfo(issueUrl) { UseShellExecute = true })?.Dispose();
            }

            // Linux: the clipboard's text lives only as long as the program that put it there, unless a clipboard
            // manager keeps it (Game Mode has none); the user, 2026-12-01: say so.
            Note = OperatingSystem.IsWindows()
                ? "Opening the issue page in your browser; its text is on the clipboard too."
                : "Opening the issue page in your browser; its text is on the clipboard too. Keep this window open until the text is pasted.";
        }
        catch (System.ComponentModel.Win32Exception)
        {
            Note = "The issue page could not be opened.";
        }
    }
}
