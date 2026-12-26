using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using ConkerLauncher.Services;
using ConkerLauncher.ViewModels;
using ConkerLauncher.Views;

namespace ConkerLauncher;

public sealed partial class App : Application
{
    public override void Initialize() => AvaloniaXamlLoader.Load(this);

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            // "--report-crash --save-dir <folder>" (native Linux, N3.11 step 2, SPEC 9.2 "Crash"): started by the
            // crashed game's report child; the window is only the Report Bug pop-up. Windows keeps its own window.
            // "--report-freeze" (session 13, the user: wanted): the same for a frozen game, in a freeze's words.
            bool afterFreeze = !OperatingSystem.IsWindows() && desktop.Args?.Contains("--report-freeze") == true;
            bool afterCrash = afterFreeze
                              || (!OperatingSystem.IsWindows() && desktop.Args?.Contains("--report-crash") == true);
            if (afterCrash)
            {
                SaveFolder.Given = CrashSaveDir(desktop.Args!);
            }

            var window = new MainWindow();
            var viewModel = new MainWindowViewModel(GameFolder.FromEnvironment(), window, afterCrash);
            viewModel.CloseRequested += (_, _) => window.Close();
            window.DataContext = viewModel;
            // The controller's buttons as launcher actions (to-do 121); kept alive by its Pad.Pressed handler.
            _ = new PadNavigator(window, viewModel);
            // "--updated": started by the updater (SPEC 9.3), which then closed.
            bool justUpdated = desktop.Args?.Contains("--updated") == true;
            // "--fullscreen": for TVs and handhelds (to-do 143); F11 swaps it back.
            if (desktop.Args?.Contains("--fullscreen") == true)
            {
                window.WindowState = Avalonia.Controls.WindowState.FullScreen;
            }

            if (afterCrash)
            {
                // No update check, import, asset or settings work: the pop-up, the pad, and the end when it closes.
                window.ShowCrashReportOnly();
                window.Opened += (_, _) =>
                {
                    viewModel.Pad.Start();
                    viewModel.Files.Report.OpenAfterCrash(afterFreeze);
                };
                viewModel.Files.Report.PropertyChanged += (_, p) =>
                {
                    if (p.PropertyName == nameof(ReportBugViewModel.IsOpen) && !viewModel.Files.Report.IsOpen)
                    {
                        window.Close();
                    }
                };
            }
            else
            {
                window.Opened += async (_, _) =>
                {
                    viewModel.Pad.Start();
                    // Before the tabs read settings.ini: an older version's may still be in AppData.
                    await viewModel.UserFiles.MoveInAsync();
                    await viewModel.LoadAsync();
                    // Game assets missing or stale (to-do 43; an update brings no import): made once now.
                    await Task.WhenAll(viewModel.Files.CheckLatestDecensorAsync(), viewModel.CheckForUpdateAsync(justUpdated),
                                       viewModel.Files.PrepareAssetsIfStaleAsync(), viewModel.CheckGraphicsAsync());
                    // The context pads (to-do 464): their sizes for the Files tab, and the one-time pop-up.
                    await viewModel.Files.CheckPadsAsync();
                    await viewModel.MaybeOfferPadsAsync();
                };
            }

            // A change made just before closing is still waiting to be written.
            window.Closing += (_, _) => viewModel.Flush();
            // (A launcher that dies closes the helper's input too: it quits by itself.)
            window.Closed += (_, _) => viewModel.Pad.Dispose();
            desktop.MainWindow = window;
        }

        base.OnFrameworkInitializationCompleted();
    }

    /// <summary>The crashed game's save folder (<c>--save-dir &lt;folder&gt;</c>), or null: the launcher's own.</summary>
    private static string? CrashSaveDir(string[] args)
    {
        int at = Array.IndexOf(args, "--save-dir");
        return at >= 0 && at + 1 < args.Length && args[at + 1].Length > 0 ? Path.GetFullPath(args[at + 1]) : null;
    }
}
