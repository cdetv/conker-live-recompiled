using System.Runtime.InteropServices;
using Avalonia;

namespace ConkerLauncher;

internal static class Program
{
    [STAThread]
    public static int Main(string[] args)
    {
        // The firewall rule for LAN play, run elevated by the launcher itself (Services/Firewall.cs):
        // no window, an exit code.
        if (args.Length > 0 && args[0] == "--firewall")
        {
            return Services.Firewall.RunCommand(args);
        }

        return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    // Also used by the Avalonia previewer.
    public static AppBuilder BuildAvaloniaApp()
    {
        AppBuilder builder = AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .LogToTrace();
        // Under Wine (Proton) DirectComposition and WinUI composition are stubs: the
        // window stayed white (Wine 11.21, 2026-11-14; r-linux-proton.md R10). There the
        // window draws through a redirection surface with Avalonia's software renderer.
        if (OnWine())
            builder = builder.With(new Win32PlatformOptions
            {
                CompositionMode = [Win32CompositionMode.RedirectionSurface],
                RenderingMode = [Win32RenderingMode.Software],
            });
        // Native Linux: the launcher draws its own frame as on Windows (SPEC 9.3, user 2026-12-01).
#pragma warning disable AVALONIA_X11_CSD
        if (OperatingSystem.IsLinux())
            builder = builder.With(new X11PlatformOptions { EnableDrawnDecorations = true });
#pragma warning restore AVALONIA_X11_CSD
        return builder;
    }

    /// <summary>Wine's ntdll exports wine_get_version; Windows' does not.</summary>
    public static bool OnWine()
    {
        if (!OperatingSystem.IsWindows())
            return false;
        nint ntdll = GetModuleHandleW("ntdll.dll");
        return ntdll != 0 && GetProcAddress(ntdll, "wine_get_version") != 0;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern nint GetModuleHandleW(string name);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, BestFitMapping = false)]
    private static extern nint GetProcAddress(nint module, string name);
}
