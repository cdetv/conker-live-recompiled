using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace ConkerLauncher.Services;

/// <summary>
/// Add to Steam on native Linux (SPEC 9.8; user 2026-12-01): the parts <see cref="SteamShortcut"/>
/// does differently there, with <c>release/add-to-steam.sh</c>'s choices: Steam's folder from the
/// usual places (native, Flatpak, Snap), the account also from <c>registry.vdf</c>, Steam closed with
/// <c>steam -shutdown</c> and started again in a session of its own, and no compatibility tool
/// (Proton) forced for the shortcut's app id in <c>config.vdf</c>.
/// </summary>
internal static class SteamLinux
{
    /// <summary>Where Steam keeps its files, in add-to-steam.sh's order (links followed, the same folder once).</summary>
    private static readonly string[] SteamDirs =
    [
        ".steam/steam",
        ".local/share/Steam",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam",   // Flatpak
        ".steam/root",
        "snap/steam/common/.local/share/Steam",                  // Snap
    ];

    private const string FlatpakDir = "/.var/app/com.valvesoftware.Steam/";

    // config.vdf: the compatibility tool forced per app id (add-to-steam.sh writes Proton 11 there for the .exe).
    private static readonly string[] CompatPath = ["InstallConfigStore", "Software", "Valve", "Steam", "CompatToolMapping"];

    /// <summary>
    /// Steam's folder (one with <c>userdata</c>; with several, the one signed in to last, where the
    /// script asks) and the command that runs it: <c>flatpak run com.valvesoftware.Steam</c> for the
    /// Flatpak, else <c>steam</c> on the PATH, else the folder's <c>steam.sh</c>. Null: no Steam.
    /// </summary>
    public static SteamInstall? Find()
    {
        string home = LinuxDesktop.Home;
        List<string> roots = [];
        foreach (string dir in SteamDirs)
        {
            if (TryRealPath(Path.Combine(home, dir)) is { } root && Directory.Exists(Path.Combine(root, "userdata")) && !roots.Contains(root))
            {
                roots.Add(root);
            }
        }

        if (roots.Count == 0)
        {
            return null;
        }

        string steam = roots.MaxBy(r => LastWrite(Path.Combine(r, "config", "loginusers.vdf")))!;
        if (IsFlatpak(steam))
        {
            return new SteamInstall(steam, Which("flatpak") ?? Path.Combine(steam, "no-flatpak-command"), ["run", "com.valvesoftware.Steam"]);
        }

        string script = Path.Combine(steam, "steam.sh");
        return new SteamInstall(steam, Which("steam") ?? (File.Exists(script) ? script : Path.Combine(steam, "no-steam-command")));
    }

    /// <summary>A process named <c>steam</c> runs (its <c>/proc</c> name, as add-to-steam.sh asks).</summary>
    public static bool Running() => Processes().Any(p => p.Comm == "steam");

    /// <summary>
    /// The launcher was started by Steam: a process above it is Steam's <c>reaper</c> (it runs every
    /// game Steam starts and ends them as Steam exits) or Steam itself.
    /// </summary>
    public static bool StartedBySteam()
    {
        int pid = Stat(Environment.ProcessId)?.Parent ?? 0;
        for (int hops = 0; pid > 1 && hops < 64; hops++)
        {
            if (Stat(pid) is not { } p)
            {
                return false;
            }

            if (p.Comm is "reaper" or "steam")
            {
                return true;
            }

            pid = p.Parent;
        }

        return false;
    }

    /// <summary>
    /// Runs Steam's command with <paramref name="arg"/> (<c>-shutdown</c>), or starts Steam (null): in a
    /// session of its own (<c>setsid</c>, as the script's start_new_session) so it outlives the
    /// launcher, its output to /dev/null as the script's.
    /// </summary>
    public static void Run(SteamInstall steam, string? arg)
    {
        var start = new ProcessStartInfo("/bin/sh")
        {
            UseShellExecute = false,
            WorkingDirectory = arg is null ? LinuxDesktop.Home : steam.Root,
        };
        start.ArgumentList.Add("-c");
        start.ArgumentList.Add("exec \"$@\" > /dev/null 2>&1 < /dev/null");
        start.ArgumentList.Add("sh");
        if (arg is null && Which("setsid") is { } setsid)
        {
            start.ArgumentList.Add(setsid);
        }

        start.ArgumentList.Add(steam.Exe);
        foreach (string a in steam.Args ?? [])
        {
            start.ArgumentList.Add(a);
        }

        if (arg is not null)
        {
            start.ArgumentList.Add(arg);
        }

        Process.Start(start)?.Dispose();
    }

    /// <summary>
    /// The signed-in account Steam's <c>registry.vdf</c> names (<c>Registry/HKCU/Software/Valve/Steam/
    /// ActiveProcess/ActiveUser</c>, the Windows registry's value): older Steams write it while they run,
    /// newer ones may not (then the launcher goes by <c>loginusers.vdf</c>, as on Windows).
    /// </summary>
    public static string? ActiveUser(string root)
    {
        string file = IsFlatpak(root)
            ? Path.Combine(LinuxDesktop.Home, ".var/app/com.valvesoftware.Steam/.steam/registry.vdf")
            : Path.Combine(LinuxDesktop.Home, ".steam/registry.vdf");
        try
        {
            List<TextVdf.Node>? level = TextVdf.Parse(File.ReadAllText(file));
            TextVdf.Node? node = null;
            foreach (string key in (string[])["Registry", "HKCU", "Software", "Valve", "Steam", "ActiveProcess", "ActiveUser"])
            {
                node = level?.FirstOrDefault(n => n.Key.Equals(key, StringComparison.OrdinalIgnoreCase));
                if (node is null)
                {
                    return null;
                }

                level = node.Children;
            }

            return node?.Value is { } value && uint.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out uint id) && id != 0
                ? id.ToString(CultureInfo.InvariantCulture)
                : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or FormatException)
        {
            return null;
        }
    }

    /// <summary>
    /// <c>config.vdf</c>'s bytes without a compatibility tool for <paramref name="appId"/> (its
    /// CompatToolMapping entry cut out with its lines, as add-to-steam.sh splices; every other byte
    /// stays), or the same bytes when there is none. A file that can't be read throws FormatException.
    /// </summary>
    public static byte[] WithoutCompatTool(byte[] config, uint appId)
    {
        // Latin-1: one char per byte, so the cut keeps every other byte as it was (the syntax is ASCII).
        string text = Encoding.Latin1.GetString(config);
        string id = appId.ToString(CultureInfo.InvariantCulture);
        List<Node> level = Parse(text);
        foreach (string key in CompatPath)
        {
            if (Child(level, key) is not { Items: { } items })
            {
                return config;
            }

            level = items;
        }

        if (Child(level, id) is not { } entry)
        {
            return config;
        }

        int from = LineStart(text, entry.Start);
        int to = LineEnd(text, entry.Items is not null ? entry.Close + 1 : entry.End);
        string cut = text[..from] + text[to..];
        if (CompatTool(cut, id))
        {
            throw new FormatException("the compatibility tool entry is still there after it was cut");
        }

        return Encoding.Latin1.GetBytes(cut);
    }

    /// <summary>A path with links followed (libc's realpath), or its full path when that fails.</summary>
    public static string RealPath(string path) => TryRealPath(path) ?? Path.GetFullPath(path);

    /// <summary>A shortcut's path as Steam may keep it ("~/Games/..."): the home folder put in.</summary>
    public static string ExpandHome(string path) =>
        path == "~" || path.StartsWith("~/", StringComparison.Ordinal) ? LinuxDesktop.Home + path[1..] : path;

    private static bool IsFlatpak(string root) => (root + "/").Contains(FlatpakDir, StringComparison.Ordinal);

    private static DateTime LastWrite(string file) => File.Exists(file) ? File.GetLastWriteTimeUtc(file) : DateTime.MinValue;

    /// <summary>A command on the PATH, or null.</summary>
    private static string? Which(string name)
    {
        foreach (string dir in (Environment.GetEnvironmentVariable("PATH") ?? "/usr/local/bin:/usr/bin:/bin").Split(':'))
        {
            if (dir.Length > 0 && dir[0] == '/' && File.Exists(Path.Combine(dir, name)))
            {
                return Path.Combine(dir, name);
            }
        }

        return null;
    }

    private static string? TryRealPath(string path)
    {
        try
        {
            nint resolved = RealPathNative(path, 0);
            if (resolved == 0)
            {
                return null;
            }

            try
            {
                return Marshal.PtrToStringUTF8(resolved);
            }
            finally
            {
                FreeNative(resolved);
            }
        }
        catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException)
        {
            return Path.Exists(path) ? Path.GetFullPath(path) : null;
        }
    }

    /// <summary>Every process's name (<c>comm</c>) and parent, from <c>/proc</c>.</summary>
    private static IEnumerable<(int Pid, int Parent, string Comm)> Processes()
    {
        List<string> dirs;
        try
        {
            dirs = [.. Directory.EnumerateDirectories("/proc")];
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            dirs = [];
        }

        foreach (string dir in dirs)
        {
            if (int.TryParse(Path.GetFileName(dir), NumberStyles.None, CultureInfo.InvariantCulture, out int pid) && Stat(pid) is { } p)
            {
                yield return (pid, p.Parent, p.Comm);
            }
        }
    }

    /// <summary><c>/proc/&lt;pid&gt;/stat</c>: the name in brackets (it may hold spaces), then the state and the parent.</summary>
    private static (int Parent, string Comm)? Stat(int pid)
    {
        try
        {
            string s = File.ReadAllText($"/proc/{pid}/stat");
            int open = s.IndexOf('(', StringComparison.Ordinal), close = s.LastIndexOf(')');
            if (open < 0 || close < open)
            {
                return null;
            }

            string[] rest = s[(close + 1)..].Split(' ', StringSplitOptions.RemoveEmptyEntries);
            return rest.Length > 1 && int.TryParse(rest[1], NumberStyles.Integer, CultureInfo.InvariantCulture, out int parent)
                ? (parent, s[(open + 1)..close])
                : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return null;    // gone meanwhile, or not ours to read
        }
    }

    [DllImport("libc", EntryPoint = "realpath")]
    private static extern nint RealPathNative([MarshalAs(UnmanagedType.LPUTF8Str)] string path, nint resolved);

    [DllImport("libc", EntryPoint = "free")]
    private static extern void FreeNative(nint pointer);

    // ── Text KeyValues with places (add-to-steam.sh's vdf_tokens / vdf_parse) ──────────────────

    /// <summary>One entry: its key and where it starts; a block's entries and its closing brace, or a value and its end.</summary>
    private sealed class Node(string key, int start)
    {
        public string Key { get; } = key;

        public int Start { get; } = start;

        public List<Node>? Items { get; set; }

        public int Close { get; set; }

        public string? Value { get; set; }

        public int End { get; set; }
    }

    private static bool CompatTool(string text, string id)
    {
        List<Node> level = Parse(text);
        foreach (string key in CompatPath.Append(id))
        {
            if (Child(level, key) is not { Items: { } items })
            {
                return false;
            }

            level = items;
        }

        return Child(level, "name") is not null;
    }

    private static Node? Child(List<Node>? items, string key) =>
        items?.FirstOrDefault(n => n.Key.Equals(key, StringComparison.OrdinalIgnoreCase));

    /// <summary>The start of <paramref name="at"/>'s line when only blanks come before it on that line.</summary>
    private static int LineStart(string text, int at)
    {
        int start = text.LastIndexOf('\n', Math.Max(0, at - 1)) + 1;
        return start <= at && text[start..at].Trim().Length == 0 ? start : at;
    }

    /// <summary>Just past <paramref name="at"/>'s line end when only blanks follow on that line.</summary>
    private static int LineEnd(string text, int at)
    {
        int nl = text.IndexOf('\n', at);
        int end = nl < 0 ? text.Length : nl + 1;
        return text[at..end].Trim().Length == 0 ? end : at;
    }

    private static List<(char Kind, int Start, int End)> Tokens(string text)
    {
        List<(char, int, int)> tokens = [];
        int i = 0, n = text.Length;
        while (i < n)
        {
            char c = text[i];
            if (char.IsWhiteSpace(c))
            {
                i++;
            }
            else if (c == '/' && i + 1 < n && text[i + 1] == '/')
            {
                int j = text.IndexOf('\n', i);
                i = j < 0 ? n : j;
            }
            else if (c is '{' or '}')
            {
                tokens.Add((c, i, i + 1));
                i++;
            }
            else if (c == '"')
            {
                int j = i + 1;
                while (j < n && text[j] != '"')
                {
                    j += text[j] == '\\' ? 2 : 1;
                }

                if (j >= n)
                {
                    throw new FormatException("a quote is not closed");
                }

                tokens.Add(('s', i, j + 1));
                i = j + 1;
            }
            else
            {
                int j = i;
                while (j < n && !char.IsWhiteSpace(text[j]) && text[j] is not ('{' or '}' or '"'))
                {
                    j++;
                }

                tokens.Add(('s', i, j));
                i = j;
            }
        }

        return tokens;
    }

    private static List<Node> Parse(string text)
    {
        List<(char Kind, int Start, int End)> tokens = Tokens(text);
        int pos = 0;

        string Unquote((char Kind, int Start, int End) t)
        {
            string s = text[t.Start..t.End];
            return s.StartsWith('"') ? s[1..^1] : s;
        }

        (List<Node> Items, int? Close) Block()
        {
            List<Node> items = [];
            while (pos < tokens.Count)
            {
                (char Kind, int Start, int End) token = tokens[pos];
                if (token.Kind == '}')
                {
                    pos++;
                    return (items, token.Start);
                }

                if (token.Kind != 's' || pos + 1 >= tokens.Count)
                {
                    throw new FormatException($"unexpected text at character {token.Start}");
                }

                (char Kind, int Start, int End) value = tokens[pos + 1];
                pos += 2;
                var node = new Node(Unquote(token), token.Start);
                if (value.Kind == '{')
                {
                    (List<Node> inner, int? close) = Block();
                    node.Items = inner;
                    node.Close = close ?? throw new FormatException("a block is not closed");
                }
                else if (value.Kind == 's')
                {
                    node.Value = Unquote(value);
                    node.End = value.End;
                }
                else
                {
                    throw new FormatException($"unexpected '}}' at character {value.Start}");
                }

                items.Add(node);
            }

            return (items, null);
        }

        (List<Node> top, int? stray) = Block();
        return stray is null ? top : throw new FormatException($"unexpected '}}' at character {stray}");
    }
}
