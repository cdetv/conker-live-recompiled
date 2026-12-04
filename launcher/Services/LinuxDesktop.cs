using System.Diagnostics;

namespace ConkerLauncher.Services;

/// <summary>
/// What the launcher asks of the desktop on native Linux (N3.12; Windows keeps Explorer and
/// the shell's folders): folders and web pages open with <c>xdg-open</c>, the user's folders
/// come from <c>user-dirs.dirs</c> (XDG), and the file browser's drives are the mount points a
/// player keeps files on.
/// </summary>
public static class LinuxDesktop
{
    /// <summary>
    /// Opens a folder in the file manager, or a web page in the browser, with <c>xdg-open</c>
    /// (throws <see cref="System.ComponentModel.Win32Exception"/> when there is none).
    /// </summary>
    public static void Open(string pathOrUrl)
    {
        var start = new ProcessStartInfo("xdg-open") { UseShellExecute = false };
        start.ArgumentList.Add(pathOrUrl);
        // Started by Steam, the launcher (and the game, whose crash report starts it: N3.11) has Steam's overlay
        // library in LD_PRELOAD; the browser or file manager is a program of the desktop's, not ours. SDL's
        // SDL_OpenURL drops it the same way ("so Chrome opens correctly when launched by Steam").
        start.Environment.Remove("LD_PRELOAD");
        Process.Start(start)?.Dispose();
    }

    /// <summary>The home folder.</summary>
    public static string Home => Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);

    /// <summary>
    /// Shown by gamescope (the Steam Deck's Game Mode, or gamescope started by hand): it sets
    /// <c>GAMESCOPE_WAYLAND_DISPLAY</c> for what it runs (its Vulkan layer reads it the same way).
    /// No window manager there: a window can't be minimised, moved or resized.
    /// </summary>
    public static bool UnderGamescope =>
        !OperatingSystem.IsWindows() && (Environment.GetEnvironmentVariable("GAMESCOPE_WAYLAND_DISPLAY") is { Length: > 0 } || InGamescopeSession);

    /// <summary>
    /// The desktop session itself is gamescope (Game Mode: <c>XDG_CURRENT_DESKTOP=gamescope</c>, as its
    /// session file's <c>DesktopNames</c>); Steam is that session's shell, so closing it ends the session.
    /// A gamescope started inside Desktop Mode (a game's launch options) keeps the desktop's name.
    /// </summary>
    public static bool InGamescopeSession =>
        !OperatingSystem.IsWindows() && Environment.GetEnvironmentVariable("XDG_CURRENT_DESKTOP") is { } desktop
        && desktop.Split(':').Any(d => d.Equals("gamescope", StringComparison.OrdinalIgnoreCase));

    /// <summary>
    /// A user folder as the desktop names it: <c>XDG_&lt;key&gt;_DIR</c> in
    /// <c>$XDG_CONFIG_HOME/user-dirs.dirs</c> (<c>"$HOME/Downloads"</c>), else <c>~/&lt;fallback&gt;</c>.
    /// </summary>
    public static string UserDir(string key, string fallback)
    {
        string home = Home;
        string config = Environment.GetEnvironmentVariable("XDG_CONFIG_HOME") is { Length: > 0 } c && c[0] == '/'
            ? c
            : Path.Combine(home, ".config");
        try
        {
            string want = $"XDG_{key}_DIR=";
            foreach (string line in File.ReadLines(Path.Combine(config, "user-dirs.dirs")))
            {
                string t = line.Trim();
                if (!t.StartsWith(want, StringComparison.Ordinal))
                {
                    continue;
                }

                string value = t[want.Length..].Trim('"');
                value = value.StartsWith("$HOME", StringComparison.Ordinal) ? home + value["$HOME".Length..] : value;
                if (value.Length > 0 && value[0] == '/')
                {
                    return Path.TrimEndingDirectorySeparator(value);
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // No user-dirs.dirs: the usual name.
        }

        return Path.Combine(home, fallback);
    }

    /// <summary>
    /// A mount point the file browser lists (Places): the root, a separate <c>/home</c>, and
    /// what is mounted under <c>/media</c>, <c>/run/media</c> (USB sticks, a Steam Deck's SD
    /// card) or <c>/mnt</c> (WSL's Windows drives); never <c>/proc</c>, <c>/sys</c>, <c>/boot</c>,
    /// snaps and the like, nor in-memory file systems.
    /// </summary>
    public static bool IsPlace(DriveInfo drive)
    {
        if (drive.DriveType is not (DriveType.Fixed or DriveType.Removable or DriveType.Network or DriveType.CDRom))
        {
            return false;
        }

        string path = drive.Name.Length > 1 ? Path.TrimEndingDirectorySeparator(drive.Name) : drive.Name;
        return path is "/" or "/home"
            || Under(path, "/media") || Under(path, "/run/media")
            // WSL's own mounts (/mnt/wsl, /mnt/wslg/...) are the system's, not the player's.
            || (Under(path, "/mnt") && !path.StartsWith("/mnt/wsl", StringComparison.Ordinal));
    }

    private static bool Under(string path, string folder) =>
        path.StartsWith(folder + "/", StringComparison.Ordinal) && path.Length > folder.Length + 1;
}
