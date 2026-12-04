using System.Diagnostics;
using System.Globalization;
using System.Net.Http.Headers;
using System.Text;
using Microsoft.Win32;

namespace ConkerLauncher.Services;

/// <summary>
/// Steam's folder and <c>steam.exe</c>, from the registry. Native Linux: the command that runs Steam
/// (<c>steam</c>, <c>steam.sh</c>, or <c>flatpak</c> with <see cref="Args"/> <c>run com.valvesoftware.Steam</c>).
/// </summary>
public sealed record SteamInstall(string Root, string Exe, string[]? Args = null);

/// <summary>Why Add to Steam can't run here (native Linux only; Windows is never blocked).</summary>
public enum SteamBlock
{
    None,

    /// <summary>The Steam Deck's Game Mode (a gamescope session): Steam is its shell, closing it ends the session.</summary>
    GameMode,

    /// <summary>Steam started the launcher: closing Steam would take the launcher with it (Steam's reaper).</summary>
    StartedBySteam,
}

/// <summary>What Add to Steam did: a shortcut updated (or added), how many pictures, for which account.</summary>
public sealed record SteamResult(bool Updated, int Pictures, int PicturesWanted, string Account, int ProtonShortcuts = 0,
                                 int OtherCopies = 0);

/// <summary>
/// Native Linux: what Add to Steam does with a shortcut to the Windows version run through Proton in the same
/// account (the user, 2026-12-01: ask, replace or keep both; kept ones get " (Proton)" at the end of their name),
/// and with one to another native copy (the user, 2026-12-03: the tarball's and the AppImage's; " (tarball)" or
/// " (AppImage)").
/// </summary>
public enum ProtonShortcut
{
    None,
    Replace,
    KeepBoth,
}

/// <summary>Add to Steam stopped; the message says why (for the Files tab, in the language shown).</summary>
public sealed class SteamException(Said text) : Exception
{
    public Said Text { get; } = text;

    public override string Message => Text.ToString();
}

/// <summary>
/// Add to Steam on Windows (to-do 285, SPEC 9.3): the launcher as a non-Steam game in the
/// player's Steam library, with the SteamGridDB artwork. Steam is closed meanwhile (it
/// rewrites its shortcut list when it exits) and started again. A shortcut to the same
/// launcher is updated, never doubled. Under Wine (Proton) this is hidden: the release zip's
/// <c>add-to-steam.sh</c> does it (the same file formats, plus Proton 11). Native Linux (SPEC
/// 9.8, user 2026-12-01): the same shortcut to the native <c>conker-launcher</c>, found and
/// written as <c>add-to-steam.sh</c> does, with no compatibility tool for it.
/// </summary>
public static class SteamShortcut
{
    /// <summary>The shortcut's name in Steam (as <c>add-to-steam.sh</c>).</summary>
    public const string AppName = "Conker: Live & Recompiled";

    /// <summary>
    /// The SteamGridDB pictures the user picked (to-do 285): the end of Steam's file name in
    /// <c>userdata\&lt;account&gt;\config\grid</c> (after the shortcut's app id) and the direct
    /// link. Downloaded when the player clicks, never shipped (README credits the artists).
    /// </summary>
    private static readonly (string File, string Url)[] Art =
    [
        ("p.png", "https://cdn2.steamgriddb.com/grid/b31f094b6e677231d81e5b2a4b8c8aca.png"),      // cover 600x900, PopASquatt
        (".png", "https://cdn2.steamgriddb.com/grid/156bc0f12ef530de66826ad4b82a98af.png"),       // wide 920x430, PopASquatt
        ("_hero.png", "https://cdn2.steamgriddb.com/hero/9965b21b3968b6abc41143236b035c8c.png"),  // background, Jiquita
        ("_logo.png", "https://cdn2.steamgriddb.com/logo/8e7ad86ada2d18c6d7b0f5655a642a45.png"),  // logo, PopASquatt
        ("_icon.png", "https://cdn2.steamgriddb.com/icon/f50d8aa7aa4204ac97b2ef3ed37476f6.png"),  // icon, EVE Online
    ];

    private const string IconFile = "_icon.png";

    private static readonly HttpClient Http = CreateClient();

    /// <summary>Real Windows and native Linux: under Wine (Proton) the button is hidden and the Linux script does this.</summary>
    public static bool Supported => (OperatingSystem.IsWindows() && !Program.OnWine()) || OperatingSystem.IsLinux();

    /// <summary>
    /// Native Linux: in Game Mode (gamescope's session) Steam can't be closed for this, nor when Steam
    /// started the launcher (its reaper ends a game's processes as Steam exits). Windows: never.
    /// </summary>
    public static SteamBlock Blocked() =>
        !OperatingSystem.IsLinux() ? SteamBlock.None
        : LinuxDesktop.InGamescopeSession ? SteamBlock.GameMode
        : SteamLinux.StartedBySteam() ? SteamBlock.StartedBySteam
        : SteamBlock.None;

    /// <summary>
    /// Steam on this PC (the registry's <c>SteamPath</c>, with <c>steam.exe</c> there), or null.
    /// <c>CONKER_LAUNCHER_STEAM_DIR</c> (development only): a Steam folder used instead (a copy of
    /// Steam's files for tests); Steam itself is then neither closed nor started.
    /// </summary>
    public static SteamInstall? Find()
    {
        if (Environment.GetEnvironmentVariable("CONKER_LAUNCHER_STEAM_DIR") is { Length: > 0 } testDir)
        {
            return new SteamInstall(Path.GetFullPath(testDir), Path.Combine(Path.GetFullPath(testDir), "no-steam.exe"));
        }

        if (OperatingSystem.IsLinux())
        {
            return SteamLinux.Find();
        }

        if (!OperatingSystem.IsWindows())
        {
            return null;
        }

        try
        {
            using RegistryKey? key = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam");
            if (key?.GetValue("SteamPath") is not string path || path.Length == 0)
            {
                return null;
            }

            string root = Path.GetFullPath(path);
            string exe = key.GetValue("SteamExe") is string e && e.Length > 0 ? Path.GetFullPath(e) : Path.Combine(root, "steam.exe");
            return File.Exists(exe) ? new SteamInstall(root, exe) : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Security.SecurityException or ArgumentException)
        {
            return null;
        }
    }

    public static bool IsRunning()
    {
        if (OperatingSystem.IsLinux())
        {
            return SteamLinux.Running();
        }

        Process[] steam = Process.GetProcessesByName("steam");
        foreach (Process p in steam)
        {
            p.Dispose();
        }

        return steam.Length > 0;
    }

    /// <summary>What a kept shortcut to the Windows version gets at the end of its name (native Linux).</summary>
    public const string ProtonSuffix = " (Proton)";

    /// <summary>
    /// Native Linux: the names of the shortcuts to the Windows version (<c>conker-launcher.exe</c>, or
    /// <c>conker.exe</c> as older instructions added it; run through Proton) in the account that gets the new
    /// one, before Steam is closed. Empty when there are none or the list can't be read (Add to Steam then says
    /// why itself).
    /// </summary>
    public static List<string> FindProton(SteamInstall steam)
    {
        if (!OperatingSystem.IsLinux())
        {
            return [];
        }

        try
        {
            (string account, _) = PickAccount(steam.Root);
            string file = Path.Combine(steam.Root, "userdata", account, "config", "shortcuts.vdf");
            if (!File.Exists(file) || new FileInfo(file).Length == 0)
            {
                return [];
            }

            List<BinaryVdf.Field> top = BinaryVdf.Read(File.ReadAllBytes(file));
            return [.. ProtonEntries(top).Select(e => BinaryVdf.Get(e.Children, "AppName") is { Kind: BinaryVdf.Text } n ? n.Text : "")];
        }
        catch (Exception e) when (e is SteamException or IOException or UnauthorizedAccessException or FormatException)
        {
            return [];
        }
    }

    /// <summary>The shortcut list's entries that start the Windows version (see <see cref="FindProton"/>).</summary>
    private static List<BinaryVdf.Field> ProtonEntries(List<BinaryVdf.Field> top) =>
        [.. (top.Find(f => f.Kind == BinaryVdf.Block && f.Key.Equals("shortcuts", StringComparison.OrdinalIgnoreCase))?.Children ?? [])
            .Where(e => e.Kind == BinaryVdf.Block && BinaryVdf.Get(e.Children, "exe") is { Kind: BinaryVdf.Text } f && IsWindowsVersion(f.Text))];

    private static bool IsWindowsVersion(string stored)
    {
        string name = Path.GetFileName(stored.Trim().Trim('"').Replace('\\', '/'));
        return name.Equals("conker-launcher.exe", StringComparison.OrdinalIgnoreCase) || name.Equals("conker.exe", StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>What a kept shortcut to another native copy gets at the end of its name, by what it starts.</summary>
    public const string AppImageSuffix = " (AppImage)";

    /// <inheritdoc cref="AppImageSuffix"/>
    public const string TarballSuffix = " (tarball)";

    /// <summary>A shortcut to another native copy: its name, what it starts, the name it gets when kept.</summary>
    public sealed record OtherCopy(string Name, string Exe)
    {
        public string KeptName => Name.EndsWith(CopySuffix(Exe), StringComparison.OrdinalIgnoreCase) ? Name : Name + CopySuffix(Exe);
    }

    /// <summary>
    /// Native Linux (the user, 2026-12-03, to-do 346): the shortcuts to another copy of the native version in the
    /// account that gets the new one: a <c>conker-launcher</c> or <c>conker</c> (the tarball's) or a Conker
    /// <c>.AppImage</c> other than <paramref name="launcherExe"/> (that one is updated). Empty when there are none or
    /// the list can't be read.
    /// </summary>
    public static List<OtherCopy> FindOtherCopies(SteamInstall steam, string launcherExe)
    {
        if (!OperatingSystem.IsLinux())
        {
            return [];
        }

        try
        {
            (string account, _) = PickAccount(steam.Root);
            string file = Path.Combine(steam.Root, "userdata", account, "config", "shortcuts.vdf");
            if (!File.Exists(file) || new FileInfo(file).Length == 0)
            {
                return [];
            }

            List<BinaryVdf.Field> top = BinaryVdf.Read(File.ReadAllBytes(file));
            return [.. CopyEntries(top, launcherExe).Select(e => new OtherCopy(
                BinaryVdf.Get(e.Children, "AppName") is { Kind: BinaryVdf.Text } n ? n.Text : "",
                BinaryVdf.Get(e.Children, "exe") is { Kind: BinaryVdf.Text } x ? x.Text.Trim().Trim('"') : ""))];
        }
        catch (Exception e) when (e is SteamException or IOException or UnauthorizedAccessException or FormatException)
        {
            return [];
        }
    }

    /// <summary>The shortcut list's entries that start another native copy (see <see cref="FindOtherCopies"/>).</summary>
    private static List<BinaryVdf.Field> CopyEntries(List<BinaryVdf.Field> top, string launcherExe) =>
        [.. (top.Find(f => f.Kind == BinaryVdf.Block && f.Key.Equals("shortcuts", StringComparison.OrdinalIgnoreCase))?.Children ?? [])
            .Where(e => e.Kind == BinaryVdf.Block && BinaryVdf.Get(e.Children, "exe") is { Kind: BinaryVdf.Text } f
                        && IsNativeCopy(f.Text) && !SameFile(f.Text, launcherExe))];

    private static bool IsNativeCopy(string stored)
    {
        string name = Path.GetFileName(stored.Trim().Trim('"'));
        return name is "conker-launcher" or "conker"
            || (name.EndsWith(".AppImage", StringComparison.OrdinalIgnoreCase) && name.Contains("conker", StringComparison.OrdinalIgnoreCase));
    }

    private static string CopySuffix(string exe) =>
        exe.Trim().Trim('"').EndsWith(".AppImage", StringComparison.OrdinalIgnoreCase) ? AppImageSuffix : TarballSuffix;

    /// <summary>Adds or updates the shortcut to <paramref name="launcherExe"/>; Steam is closed meanwhile and started again.</summary>
    public static async Task<SteamResult> AddAsync(SteamInstall steam, string launcherExe, IProgress<Said> progress,
                                                   ProtonShortcut proton = ProtonShortcut.None, ProtonShortcut copy = ProtonShortcut.None)
    {
        (string account, string accountName) = PickAccount(steam.Root);

        progress.Report(S("Downloading the artwork from SteamGridDB ..."));
        byte[]?[] pictures = await Task.WhenAll(Art.Select(a => DownloadAsync(a.Url)));

        if (File.Exists(steam.Exe) && IsRunning())
        {
            progress.Report(S("Closing Steam ..."));
            await CloseSteamAsync(steam);
        }
        else if (OperatingSystem.IsLinux() && Environment.GetEnvironmentVariable("CONKER_LAUNCHER_STEAM_DIR") is not { Length: > 0 }
                 && IsRunning())
        {
            // No command to close it with: Steam would write its own list over ours as it exits.
            throw new SteamException(S("Steam didn't close, so nothing was changed: close it yourself (Steam menu > Exit), then try again."));
        }

        try
        {
            progress.Report(S("Adding the shortcut ..."));
            (bool updated, int protonDone, int copiesDone) = await Task.Run(() => Write(steam.Root, account, launcherExe, pictures, proton, copy));
            return new SteamResult(updated, pictures.Count(p => p is not null), Art.Length, accountName, protonDone, copiesDone);
        }
        finally
        {
            StartSteam(steam);      // also after a failure: it was closed for this
        }
    }

    // ── Steam ───────────────────────────────────────────────────────────────────────────────

    /// <summary>
    /// The account that gets the shortcut: the one signed in while Steam runs (the registry's
    /// <c>ActiveUser</c>), else the most recent in <c>loginusers.vdf</c> (MostRecent, then
    /// AutoLogin, then its timestamp; newer Steams write no MostRecent), else the only one.
    /// </summary>
    private static (string Id, string Name) PickAccount(string root)
    {
        string userdata = Path.Combine(root, "userdata");
        List<string> folders = Directory.Exists(userdata)
            ? [.. Directory.GetDirectories(userdata).Select(Path.GetFileName).OfType<string>()
                  .Where(n => n != "0" && n.Length > 0 && n.All(char.IsAsciiDigit))]
            : [];
        if (folders.Count == 0)
        {
            throw new SteamException(S("No Steam account has signed in on this PC yet: start Steam, sign in, then try again."));
        }

        Dictionary<string, Dictionary<string, string>> users = ReadLoginUsers(root);
        string Name(string id) =>
            users.TryGetValue(id, out Dictionary<string, string>? u) && (u.GetValueOrDefault("personaname") ?? u.GetValueOrDefault("accountname")) is { Length: > 0 } n
                ? n : id;

        if (OperatingSystem.IsWindows()
            && Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam\ActiveProcess", "ActiveUser", null) is int active
            && active != 0 && folders.Contains(((uint)active).ToString(CultureInfo.InvariantCulture)))
        {
            string id = ((uint)active).ToString(CultureInfo.InvariantCulture);
            return (id, Name(id));
        }

        // Native Linux: the same value in Steam's registry.vdf, when this Steam writes it (newer ones don't).
        if (OperatingSystem.IsLinux() && SteamLinux.ActiveUser(root) is { } linuxActive && folders.Contains(linuxActive))
        {
            return (linuxActive, Name(linuxActive));
        }

        string best = folders.MaxBy(id =>
        {
            Dictionary<string, string> u = users.GetValueOrDefault(id) ?? [];
            long stamp = long.TryParse(u.GetValueOrDefault("timestamp"), NumberStyles.Integer, CultureInfo.InvariantCulture, out long t) ? t : 0;
            return (u.GetValueOrDefault("mostrecent") == "1" ? 1L << 62 : 0) + (u.GetValueOrDefault("autologin") == "1" ? 1L << 61 : 0) + stamp;
        })!;
        return (best, Name(best));
    }

    /// <summary><c>config\loginusers.vdf</c>: account id (the userdata folder's name) → its fields, keys in lower case.</summary>
    private static Dictionary<string, Dictionary<string, string>> ReadLoginUsers(string root)
    {
        Dictionary<string, Dictionary<string, string>> users = [];
        try
        {
            List<TextVdf.Node> top = TextVdf.Parse(File.ReadAllText(Path.Combine(root, "config", "loginusers.vdf")));
            foreach (TextVdf.Node user in top.FirstOrDefault(n => n.Key.Equals("users", StringComparison.OrdinalIgnoreCase))?.Children ?? [])
            {
                if (user.Children is { } fields && ulong.TryParse(user.Key, NumberStyles.Integer, CultureInfo.InvariantCulture, out ulong steamId))
                {
                    users[(steamId & 0xFFFFFFFF).ToString(CultureInfo.InvariantCulture)] = fields
                        .Where(f => f.Value is not null)
                        .GroupBy(f => f.Key.ToLowerInvariant())
                        .ToDictionary(g => g.Key, g => g.First().Value!);
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or FormatException)
        {
            // No names then: the folder number stands in.
        }

        return users;
    }

    private static async Task CloseSteamAsync(SteamInstall steam)
    {
        try
        {
            if (OperatingSystem.IsLinux())
            {
                SteamLinux.Run(steam, "-shutdown");
            }
            else
            {
                Process.Start(new ProcessStartInfo(steam.Exe, "-shutdown") { UseShellExecute = false, WorkingDirectory = steam.Root })?.Dispose();
            }
        }
        catch (System.ComponentModel.Win32Exception e)
        {
            throw new SteamException(S("Steam couldn't be closed ({0}): close it yourself, then try again.", e.Message));
        }

        Stopwatch waited = Stopwatch.StartNew();
        while (IsRunning())
        {
            if (waited.Elapsed > TimeSpan.FromSeconds(90))
            {
                throw new SteamException(S("Steam didn't close, so nothing was changed: close it yourself (Steam menu > Exit), then try again."));
            }

            await Task.Delay(500);
        }

        await Task.Delay(TimeSpan.FromSeconds(2));     // its last writes
    }

    private static void StartSteam(SteamInstall steam)
    {
        if (!File.Exists(steam.Exe))
        {
            return;     // CONKER_LAUNCHER_STEAM_DIR
        }

        try
        {
            if (OperatingSystem.IsLinux())
            {
                SteamLinux.Run(steam, null);
            }
            else
            {
                Process.Start(new ProcessStartInfo(steam.Exe) { UseShellExecute = true, WorkingDirectory = steam.Root })?.Dispose();
            }
        }
        catch (System.ComponentModel.Win32Exception)
        {
            // The player starts it; the shortcut is there either way.
        }
    }

    private static async Task<byte[]?> DownloadAsync(string url)
    {
        try
        {
            using CancellationTokenSource timeout = new(TimeSpan.FromSeconds(30));
            byte[] data = await Http.GetByteArrayAsync(new Uri(url), timeout.Token);
            return data.AsSpan().StartsWith((ReadOnlySpan<byte>)[0x89, (byte)'P', (byte)'N', (byte)'G']) ? data : null;
        }
        catch (Exception e) when (e is HttpRequestException or OperationCanceledException)
        {
            return null;    // that picture is left out; Steam shows its own there
        }
    }

    private static HttpClient CreateClient()
    {
        HttpClient client = new();
        client.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("conker-launcher", "1.0"));
        return client;
    }

    // ── The shortcut ────────────────────────────────────────────────────────────────────────

    /// <summary>
    /// Writes the shortcut (Steam closed) and the pictures; true when one to this launcher was there already, and
    /// how many shortcuts to the Windows version (<paramref name="proton"/>) and to another native copy
    /// (<paramref name="copy"/>) were taken out or renamed.
    /// </summary>
    private static (bool Updated, int Proton, int Copies) Write(string root, string account, string launcherExe, byte[]?[] pictures,
                                                                ProtonShortcut proton, ProtonShortcut copy)
    {
        string config = Path.Combine(root, "userdata", account, "config");
        string file = Path.Combine(config, "shortcuts.vdf");
        byte[]? old = File.Exists(file) && new FileInfo(file).Length > 0 ? File.ReadAllBytes(file) : null;
        List<BinaryVdf.Field> top;
        try
        {
            top = old is null ? [] : BinaryVdf.Read(old);
            if (old is not null && !BinaryVdf.Write(top).AsSpan().SequenceEqual(old))
            {
                throw new FormatException("it wouldn't be written back the same");
            }
        }
        catch (FormatException e)
        {
            throw new SteamException(S("Steam's list of non-Steam games has a form the launcher doesn't know ({0}), so nothing was changed.", e.Message));
        }

        BinaryVdf.Field? list = top.Find(f => f.Kind == BinaryVdf.Block && f.Key.Equals("shortcuts", StringComparison.OrdinalIgnoreCase));
        if (list is null)
        {
            list = new BinaryVdf.Field(BinaryVdf.Block, "shortcuts", new List<BinaryVdf.Field>());
            top.Add(list);
        }

        List<BinaryVdf.Field> entries = list.Children;

        // Native Linux (the user, 2026-12-01): the Windows version's shortcuts, as the player picked: taken out
        // (and the rest numbered 0, 1, ... again, as Steam writes them), or kept with " (Proton)" at the end of
        // their name. Their app ids stay, so their artwork and Proton setting stay theirs. The same for a shortcut
        // to another native copy (the user, 2026-12-03, to-do 346: the tarball's beside the AppImage's), kept with
        // " (AppImage)" or " (tarball)", by what it starts.
        List<uint> removedIds = [];
        bool removed = false;
        int Apply(List<BinaryVdf.Field> found, ProtonShortcut what, Func<BinaryVdf.Field, string> suffix)
        {
            if (what == ProtonShortcut.None)
            {
                return 0;
            }

            foreach (BinaryVdf.Field e in found)
            {
                if (what == ProtonShortcut.Replace)
                {
                    if (BinaryVdf.Get(e.Children, "appid") is { Kind: BinaryVdf.Int } pid && pid.Int != 0)
                    {
                        removedIds.Add(unchecked((uint)pid.Int));
                    }

                    removed |= entries.Remove(e);
                }
                else if (BinaryVdf.Get(e.Children, "AppName") is { Kind: BinaryVdf.Text } name
                         && !name.Text.EndsWith(suffix(e), StringComparison.OrdinalIgnoreCase))
                {
                    name.Value = name.Text + suffix(e);
                }
            }

            return found.Count;
        }

        int protonDone = Apply(ProtonEntries(top), proton, _ => ProtonSuffix);
        int copiesDone = Apply(CopyEntries(top, launcherExe), copy,
            e => BinaryVdf.Get(e.Children, "exe") is { Kind: BinaryVdf.Text } f ? CopySuffix(f.Text) : TarballSuffix);
        if (removed)
        {
            for (int i = 0; i < entries.Count; i++)
            {
                entries[i] = new BinaryVdf.Field(entries[i].Kind, i.ToString(CultureInfo.InvariantCulture), entries[i].Value);
            }
        }

        string exe = $"\"{launcherExe}\"";
        string startDir = $"\"{Path.GetDirectoryName(launcherExe)}{Path.DirectorySeparatorChar}\"";
        List<BinaryVdf.Field>? entry = entries
            .Where(e => e.Kind == BinaryVdf.Block)
            .Select(e => e.Children)
            .FirstOrDefault(e => BinaryVdf.Get(e, "exe") is { Kind: BinaryVdf.Text } f && SameFile(f.Text, launcherExe));
        bool updated = entry is not null;
        uint appId = entry is not null && BinaryVdf.Get(entry, "appid") is { Kind: BinaryVdf.Int } id && id.Int != 0
            ? unchecked((uint)id.Int)
            : Crc32.Compute(Encoding.UTF8.GetBytes(exe + AppName)) | 0x80000000;   // Steam's id for a non-Steam game

        string grid = Path.Combine(config, "grid");
        int iconIndex = Array.FindIndex(Art, a => a.File == IconFile);
        string? icon = pictures[iconIndex] is not null ? Path.Combine(grid, appId.ToString(CultureInfo.InvariantCulture) + IconFile) : null;
        int signedId = unchecked((int)appId);
        if (entry is null)
        {
            entry =
            [
                new(BinaryVdf.Int, "appid", signedId), new(BinaryVdf.Text, "AppName", AppName), new(BinaryVdf.Text, "Exe", exe),
                new(BinaryVdf.Text, "StartDir", startDir), new(BinaryVdf.Text, "icon", icon ?? ""), new(BinaryVdf.Text, "ShortcutPath", ""),
                new(BinaryVdf.Text, "LaunchOptions", ""), new(BinaryVdf.Int, "IsHidden", 0), new(BinaryVdf.Int, "AllowDesktopConfig", 1),
                new(BinaryVdf.Int, "AllowOverlay", 1), new(BinaryVdf.Int, "OpenVR", 0), new(BinaryVdf.Int, "Devkit", 0),
                new(BinaryVdf.Text, "DevkitGameID", ""), new(BinaryVdf.Int, "DevkitOverrideAppID", 0), new(BinaryVdf.Int, "LastPlayTime", 0),
                new(BinaryVdf.Text, "FlatpakAppID", ""), new(BinaryVdf.Block, "tags", new List<BinaryVdf.Field>()),
            ];
            int next = entries.Select(e => int.TryParse(e.Key, NumberStyles.Integer, CultureInfo.InvariantCulture, out int n) ? n : -1).DefaultIfEmpty(-1).Max() + 1;
            entries.Add(new BinaryVdf.Field(BinaryVdf.Block, next.ToString(CultureInfo.InvariantCulture), entry));
        }
        else
        {
            BinaryVdf.Set(entry, BinaryVdf.Int, "appid", signedId);
            BinaryVdf.Set(entry, BinaryVdf.Text, "AppName", AppName);
            BinaryVdf.Set(entry, BinaryVdf.Text, "Exe", exe);
            BinaryVdf.Set(entry, BinaryVdf.Text, "StartDir", startDir);
            if (icon is not null)
            {
                BinaryVdf.Set(entry, BinaryVdf.Text, "icon", icon);
            }
        }

        // Native Linux: no compatibility tool (Proton) may be forced for this app id (config.vdf's
        // CompatToolMapping, where add-to-steam.sh puts Proton 11 for the .exe): an entry is cut out.
        string configFile = Path.Combine(root, "config", "config.vdf");
        byte[]? configBefore = null, configAfter = null;
        if (OperatingSystem.IsLinux() && File.Exists(configFile))
        {
            configBefore = File.ReadAllBytes(configFile);
            try
            {
                configAfter = SteamLinux.WithoutCompatTool(configBefore, appId);
                foreach (uint gone in removedIds)
                {
                    configAfter = SteamLinux.WithoutCompatTool(configAfter, gone);   // a taken-out shortcut's Proton setting
                }
            }
            catch (FormatException e)
            {
                throw new SteamException(S("Steam's settings file (config.vdf) couldn't be read ({0}), so nothing was changed.", e.Message));
            }
        }

        Directory.CreateDirectory(grid);
        if (old is not null)
        {
            File.Copy(file, file + ".conker-backup", overwrite: true);
        }

        WriteFile(file, BinaryVdf.Write(top));
        if (configBefore is not null && configAfter is not null && !configAfter.AsSpan().SequenceEqual(configBefore))
        {
            File.Copy(configFile, configFile + ".conker-backup", overwrite: true);
            WriteFile(configFile, configAfter);
        }
        for (int i = 0; i < Art.Length; i++)
        {
            if (pictures[i] is { } data)
            {
                WriteFile(Path.Combine(grid, appId.ToString(CultureInfo.InvariantCulture) + Art[i].File), data);
            }
        }

        return (updated, protonDone, copiesDone);
    }

    private static bool SameFile(string stored, string launcherExe)
    {
        string path = stored.Trim().Trim('"');
        try
        {
            // Native Linux: case counts, and links are followed (as add-to-steam.sh's realpath).
            if (OperatingSystem.IsLinux())
            {
                return path.Length > 0 && string.Equals(SteamLinux.RealPath(SteamLinux.ExpandHome(path)), SteamLinux.RealPath(launcherExe), StringComparison.Ordinal);
            }

            return path.Length > 0 && string.Equals(Path.GetFullPath(path), Path.GetFullPath(launcherExe), StringComparison.OrdinalIgnoreCase);
        }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return false;
        }
    }

    private static void WriteFile(string path, byte[] data)
    {
        string temp = path + ".conker-new";
        File.WriteAllBytes(temp, data);
        File.Move(temp, path, overwrite: true);
    }
}

/// <summary>Steam's binary KeyValues (<c>shortcuts.vdf</c>): read and written back byte for byte.</summary>
internal static class BinaryVdf
{
    public const byte Block = 0, Text = 1, Int = 2, End = 8;

    /// <summary>One field: a block (<see cref="Children"/>), text, an int32 or other raw bytes.</summary>
    public sealed class Field(byte kind, string key, object value)
    {
        public byte Kind { get; set; } = kind;

        public string Key { get; } = key;

        public object Value { get; set; } = value;

        public List<Field> Children => (List<Field>)Value;

        public string Text => (string)Value;

        public int Int => (int)Value;
    }

    public static Field? Get(List<Field> fields, string key) =>
        fields.Find(f => f.Key.Equals(key, StringComparison.OrdinalIgnoreCase));

    /// <summary>Sets a field, keeping its key's spelling (older Steams wrote "exe", "appname"); a new one goes before the blocks.</summary>
    public static void Set(List<Field> fields, byte kind, string key, object value)
    {
        if (Get(fields, key) is { } field)
        {
            field.Kind = kind;
            field.Value = value;
            return;
        }

        int firstBlock = fields.FindIndex(f => f.Kind == Block);
        fields.Insert(firstBlock < 0 ? fields.Count : firstBlock, new Field(kind, key, value));
    }

    public static List<Field> Read(byte[] data)
    {
        int pos = 0;
        List<Field> fields = ReadBlock(data, ref pos);
        if (pos != data.Length)
        {
            throw new FormatException("bytes after the end");
        }

        return fields;
    }

    private static List<Field> ReadBlock(byte[] data, ref int pos)
    {
        List<Field> fields = [];
        while (true)
        {
            if (pos >= data.Length)
            {
                throw new FormatException("the file ends inside a block");
            }

            byte kind = data[pos++];
            if (kind == End)
            {
                return fields;
            }

            string key = ReadString(data, ref pos);
            object value = kind switch
            {
                Block => ReadBlock(data, ref pos),
                Text => ReadString(data, ref pos),
                Int => BitConverter.ToInt32(Take(data, ref pos, 4)),
                3 or 4 or 6 => Take(data, ref pos, 4),
                7 => Take(data, ref pos, 8),
                _ => throw new FormatException($"unknown field type {kind} at byte {pos - 1}"),
            };
            fields.Add(new Field(kind, key, value));
        }
    }

    private static byte[] Take(byte[] data, ref int pos, int count)
    {
        if (pos + count > data.Length)
        {
            throw new FormatException("the file ends inside a value");
        }

        byte[] bytes = data[pos..(pos + count)];
        pos += count;
        return bytes;
    }

    private static string ReadString(byte[] data, ref int pos)
    {
        int end = Array.IndexOf(data, (byte)0, pos);
        if (end < 0)
        {
            throw new FormatException("a text doesn't end");
        }

        string s = Encoding.UTF8.GetString(data, pos, end - pos);
        pos = end + 1;
        return s;
    }

    public static byte[] Write(List<Field> fields)
    {
        using MemoryStream stream = new();
        WriteBlock(stream, fields);
        return stream.ToArray();
    }

    private static void WriteBlock(MemoryStream stream, List<Field> fields)
    {
        foreach (Field f in fields)
        {
            stream.WriteByte(f.Kind);
            WriteString(stream, f.Key);
            switch (f.Value)
            {
                case List<Field> children:
                    WriteBlock(stream, children);
                    break;
                case string text:
                    WriteString(stream, text);
                    break;
                case int number:
                    stream.Write(BitConverter.GetBytes(number));
                    break;
                case byte[] raw:
                    stream.Write(raw);
                    break;
            }
        }

        stream.WriteByte(End);
    }

    private static void WriteString(MemoryStream stream, string s)
    {
        stream.Write(Encoding.UTF8.GetBytes(s));
        stream.WriteByte(0);
    }
}

/// <summary>Steam's text KeyValues (<c>loginusers.vdf</c>), read only: quoted keys and values, blocks.</summary>
internal static class TextVdf
{
    public sealed record Node(string Key, string? Value, List<Node>? Children);

    public static List<Node> Parse(string text)
    {
        int pos = 0;
        List<Node> nodes = ParseBlock(text, ref pos, top: true);
        return nodes;
    }

    private static List<Node> ParseBlock(string text, ref int pos, bool top)
    {
        List<Node> nodes = [];
        while (Next(text, ref pos) is { } token)
        {
            if (token == "}")
            {
                if (top)
                {
                    throw new FormatException("unexpected '}'");
                }

                return nodes;
            }

            string key = token;
            string value = Next(text, ref pos) ?? throw new FormatException("the file ends after a key");
            nodes.Add(value == "{"
                ? new Node(Unquote(key), null, ParseBlock(text, ref pos, top: false))
                : new Node(Unquote(key), Unquote(value), null));
        }

        return top ? nodes : throw new FormatException("a block isn't closed");
    }

    /// <summary>The next token: "{", "}" or a string (quotes kept, so a quoted "{" isn't a brace).</summary>
    private static string? Next(string text, ref int pos)
    {
        while (pos < text.Length)
        {
            char c = text[pos];
            if (char.IsWhiteSpace(c))
            {
                pos++;
            }
            else if (c == '/' && pos + 1 < text.Length && text[pos + 1] == '/')
            {
                int end = text.IndexOf('\n', pos);
                pos = end < 0 ? text.Length : end;
            }
            else if (c is '{' or '}')
            {
                pos++;
                return c.ToString();
            }
            else if (c == '"')
            {
                int start = pos++;
                while (pos < text.Length && text[pos] != '"')
                {
                    pos += text[pos] == '\\' ? 2 : 1;
                }

                pos = Math.Min(pos + 1, text.Length);
                return text[start..pos];
            }
            else
            {
                int start = pos;
                while (pos < text.Length && !char.IsWhiteSpace(text[pos]) && text[pos] is not ('{' or '}' or '"'))
                {
                    pos++;
                }

                return text[start..pos];
            }
        }

        return null;
    }

    private static string Unquote(string token) =>
        token.Length >= 2 && token[0] == '"' && token[^1] == '"' ? token[1..^1].Replace("\\\\", "\\", StringComparison.Ordinal) : token;
}

/// <summary>CRC-32 (IEEE, as zlib's): Steam's id for a non-Steam game is CRC-32(exe + name) | 0x80000000.</summary>
internal static class Crc32
{
    private static readonly uint[] Table = MakeTable();

    public static uint Compute(ReadOnlySpan<byte> data)
    {
        uint crc = 0xFFFFFFFF;
        foreach (byte b in data)
        {
            crc = Table[(crc ^ b) & 0xFF] ^ (crc >> 8);
        }

        return ~crc;
    }

    private static uint[] MakeTable()
    {
        uint[] table = new uint[256];
        for (uint i = 0; i < 256; i++)
        {
            uint c = i;
            for (int k = 0; k < 8; k++)
            {
                c = (c & 1) != 0 ? 0xEDB88320 ^ (c >> 1) : c >> 1;
            }

            table[i] = c;
        }

        return table;
    }
}
