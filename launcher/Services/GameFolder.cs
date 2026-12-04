using System.Diagnostics;

namespace ConkerLauncher.Services;

/// <summary>
/// The release folder the launcher sits in (SPEC 9.1): <c>conker.exe</c> next to it, the
/// imported disc in <c>game\</c>, the decensor patch in <c>decensor\</c>.
/// </summary>
/// <remarks>
/// Native Linux's AppImage (to-do 346, SPEC 9.8): the programs (<see cref="Root"/>) are inside the
/// AppImage, read-only and at a new place each start, so the player's things go in a data folder
/// instead (<see cref="Data"/>): <c>conker-lr-recomp-data/</c> beside the <c>.AppImage</c> file, or
/// the home folder's <c>~/.local/share/conker-lr-recomp</c> when that one can't be written (user
/// 2026-12-03). The AppImage's AppRun picks it and passes it on as <c>CONKER_DATA_DIR</c>; the game
/// reads the same variable (<c>src/data_dir.c</c>). Elsewhere both are the launcher's folder.
/// </remarks>
public sealed class GameFolder(string root, string? data = null)
{
    /// <summary>The programs and what ships with them (<c>lang/</c>, our title logo in <c>textures/</c>).</summary>
    public string Root { get; } = root;

    /// <summary>
    /// The player's things: <c>game/</c>, <c>decensor/</c>, <c>userdata/</c>, texture packs and the export, the
    /// imports' and updates' working files. <see cref="Root"/> except in the AppImage.
    /// </summary>
    public string Data { get; } = data ?? root;

    /// <summary>The game's file name: <c>conker.exe</c>, on native Linux <c>conker</c> (N3.12).</summary>
    public static string ExeName { get; } = OperatingSystem.IsWindows() ? "conker.exe" : "conker";

    /// <summary>The launcher's own file name (<c>conker-launcher.exe</c>; <c>conker-launcher</c> on Linux).</summary>
    public static string LauncherName { get; } = OperatingSystem.IsWindows() ? "conker-launcher.exe" : "conker-launcher";

    /// <summary>The variable the AppImage's AppRun names the data folder in (the game reads it too).</summary>
    public const string DataVariable = "CONKER_DATA_DIR";

    /// <summary>
    /// The <c>.AppImage</c> file this launcher runs from (the runtime's <c>APPIMAGE</c>), or null: the tarball,
    /// Windows. Only when this launcher really is inside that AppImage's <c>APPDIR</c>: a program another AppImage
    /// started (a file manager) passes its variables on to everything it starts.
    /// </summary>
    public static string? AppImage { get; } = FindAppImage();

    public string GameExe => Path.Combine(Root, ExeName);

    public string GameDir => Path.Combine(Data, "game");

    public string DefaultXbe => Path.Combine(GameDir, "default.xbe");

    public bool GameFilesImported => File.Exists(DefaultXbe);

    /// <summary>
    /// The data folder is the home folder's own (<see cref="UserFiles.AppDataPath"/>): the folder beside the
    /// AppImage couldn't be written. The user files then go right in it, as the tarball's "Home folder" choice.
    /// </summary>
    public bool DataIsHome => AppImage is not null && SamePath(Data, UserFiles.AppDataPath);

    /// <summary>
    /// The launcher's own folder. <c>CONKER_LAUNCHER_DIR</c> (development only) points it at
    /// another one, such as <c>build\Release</c> with its <c>game</c> junction.
    /// </summary>
    public static GameFolder FromEnvironment()
    {
        string root = Environment.GetEnvironmentVariable("CONKER_LAUNCHER_DIR") is { Length: > 0 } dir
            ? Path.GetFullPath(dir)
            : AppContext.BaseDirectory;
        string? data = AppImage is not null && Environment.GetEnvironmentVariable(DataVariable) is { Length: > 0 } d
                       && Path.IsPathRooted(d)
            ? Path.GetFullPath(d)
            : null;
        return new GameFolder(root, data);
    }

    /// <summary>
    /// The game running from this folder: its own file, or in the AppImage one started by another start of it
    /// (each start is at a new place: the same data folder then says it is ours).
    /// </summary>
    public bool IsOurGame(Process p)
    {
        if (string.Equals(p.MainModule?.FileName, GameExe, StringComparison.OrdinalIgnoreCase))
        {
            return true;
        }

        if (AppImage is null)
        {
            return false;
        }

        try
        {
            string prefix = DataVariable + "=";
            return File.ReadAllText($"/proc/{p.Id}/environ").Split('\0')
                .Any(v => v.StartsWith(prefix, StringComparison.Ordinal) && SamePath(v[prefix.Length..], Data));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;       // gone, or not ours to look at
        }
    }

    private static string? FindAppImage()
    {
        if (!OperatingSystem.IsLinux()
            || Environment.GetEnvironmentVariable("APPIMAGE") is not { Length: > 0 } file || !Path.IsPathRooted(file)
            || Environment.GetEnvironmentVariable("APPDIR") is not { Length: > 0 } appDir
            || Environment.ProcessPath is not { } self)
        {
            return null;
        }

        string inside = Path.TrimEndingDirectorySeparator(Path.GetFullPath(appDir)) + "/";
        return self.StartsWith(inside, StringComparison.Ordinal) ? Path.GetFullPath(file) : null;
    }

    private static bool SamePath(string a, string b) =>
        string.Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(a)),
                      Path.TrimEndingDirectorySeparator(Path.GetFullPath(b)), StringComparison.Ordinal);
}
