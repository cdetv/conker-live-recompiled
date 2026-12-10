using System.Diagnostics;
using System.IO.Compression;
using System.Reflection;

namespace ConkerLauncher.Services;

/// <summary>
/// Updates the launcher's folder to the latest release of <see cref="Repo"/> (SPEC 9.3): the
/// release zip's files replace ours, everything else in the folder stays (<c>game\</c>,
/// <c>decensor\</c>, the user files in <c>userdata\</c>, anything the player added).
/// </summary>
/// <remarks>
/// The zip is downloaded to <c>update.download</c> and unpacked to <c>update.tmp\</c> next to
/// the files, so moving them in is a rename. Each file being replaced is first renamed to
/// <c>&lt;name&gt;.update-old</c>: Windows lets a running .exe be renamed but not deleted, which
/// is how the launcher replaces itself. A failure part way puts every renamed file back. The
/// names of the old files go into <c>update.cleanup</c>; the new launcher deletes them once
/// the old one has exited. <c>CONKER_LAUNCHER_UPDATE_URL</c> (development only) replaces
/// GitHub with any URL answering in its "latest release" format.
/// </remarks>
public sealed class Updater(GameFolder folder)
{
    public const string Repo = "cdetv/conker-live-recompiled";

    private const string OldSuffix = ".update-old";

    // Native Linux (N3.12): the Linux release's .tar.gz (r5 plan 2.8, packaged in N3.13); Windows' the .zip. The
    // AppImage (to-do 346) takes the release's .AppImage and puts it in place of its own file.
    private static readonly string[] Extensions = OperatingSystem.IsWindows() ? [".zip"]
        : GameFolder.AppImage is not null ? [".AppImage"] : [".tar.gz"];

    // What every release holds (native Linux: the tarball's layout, scripts/package_linux.sh: the libraries in lib/).
    private static readonly string[] Needed = OperatingSystem.IsWindows()
        ? ["conker.exe", "xemu_apu.dll", "conker-launcher.exe"]
        : ["conker", "lib/libxemu_apu.so", "conker-launcher"];

    // Never written by an update: the player's files (SPEC 9.1).
    private static readonly string[] Protected = ["game/", "decensor/", "userdata/", "settings.ini", UserFiles.MarkerName];

    private string Download => GameFolder.AppImage is { } file ? file + ".download" : Path.Combine(folder.Root, "update.download");

    private string Staging => Path.Combine(folder.Root, "update.tmp");

    private string CleanupList => Path.Combine(folder.Root, "update.cleanup");

    /// <summary>The running launcher's version (major.minor.patch, as the VERSION file; a beta's number part).</summary>
    public static Version Current { get; } = Assembly.GetExecutingAssembly().GetName().Version is { } v
        ? new Version(v.Major, v.Minor, Math.Max(v.Build, 0))
        : new Version(0, 0, 0);

    /// <summary>
    /// The VERSION file's whole text: "1.0.0", or "1.0.0b1" for a beta build (the project's InformationalVersion;
    /// the assembly version holds numbers only).
    /// </summary>
    public static string CurrentText { get; } =
        Assembly.GetExecutingAssembly().GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion
            .Split('+')[0] is { Length: > 0 } text ? text : Current.ToString();

    /// <summary>
    /// A beta build (to-do 414, SPEC 9.3 "Beta builds never update"; the user 2026-12-09: "make sure and bX copies of
    /// the game we make in the future have updating disabled in the launcher to prevent automatic updating from the
    /// github"): its version carries a bN mark (1.0.0b1 = beta 1 of 1.0.0). It never asks GitHub for a release, never
    /// offers or installs one (Auto Update included), whatever the release feed or launcher.ini say.
    /// </summary>
    public static bool IsBeta { get; } = BetaNumber(CurrentText) is not null;

    /// <summary>A version text's numbers ("1.0.0" and "1.0.0b1" = 1.0.0), or null when it is neither.</summary>
    public static Version? NumberPart(string text)
    {
        System.Text.RegularExpressions.Match m =
            System.Text.RegularExpressions.Regex.Match(text, @"^(\d+\.\d+\.\d+)(b\d+)?$", System.Text.RegularExpressions.RegexOptions.CultureInvariant);
        return m.Success && Version.TryParse(m.Groups[1].Value, out Version? v) ? v : null;
    }

    /// <summary>The beta number of a version text ("1.0.0b1" = 1), or null for a release's ("1.0.0").</summary>
    public static int? BetaNumber(string text)
    {
        System.Text.RegularExpressions.Match m =
            System.Text.RegularExpressions.Regex.Match(text, @"^\d+\.\d+\.\d+b(\d+)$", System.Text.RegularExpressions.RegexOptions.CultureInvariant);
        return m.Success && int.TryParse(m.Groups[1].Value, System.Globalization.NumberStyles.None,
                                         System.Globalization.CultureInfo.InvariantCulture, out int n) ? n : null;
    }

    /// <summary>The latest release, from GitHub or the development override.</summary>
    public static Task<ReleaseInfo> GetLatestAsync(CancellationToken cancel) =>
        Environment.GetEnvironmentVariable("CONKER_LAUNCHER_UPDATE_URL") is { Length: > 0 } url
            ? GitHubReleases.GetLatestFromAsync(url, Extensions, cancel)
            : GitHubReleases.GetLatestAsync(Repo, Extensions, cancel);

    /// <summary>
    /// Every release, newest first, for the Version History window.
    /// <c>CONKER_LAUNCHER_HISTORY_URL</c> (development only) replaces GitHub with any URL
    /// answering in its "list releases" format.
    /// </summary>
    public static Task<List<ReleaseInfo>> GetHistoryAsync(CancellationToken cancel) =>
        Environment.GetEnvironmentVariable("CONKER_LAUNCHER_HISTORY_URL") is { Length: > 0 } url
            ? GitHubReleases.GetAllFromAsync(url, Extensions, cancel)
            : GitHubReleases.GetAllAsync(Repo, Extensions, cancel);

    /// <summary>The version a release tag names ("v0.2.0" or "0.2.0"), or null.</summary>
    public static Version? TagVersion(string tag) =>
        Version.TryParse(tag.TrimStart('v', 'V'), out Version? v) ? new Version(v.Major, v.Minor, Math.Max(v.Build, 0)) : null;

    /// <summary>
    /// True when <paramref name="release"/> is newer than this launcher and has a zip; never for a beta build. A beta's
    /// tag ("v1.0.0b1") names no version here, so a release's launcher never takes one either.
    /// </summary>
    public static bool IsNewer(ReleaseInfo release) =>
        !IsBeta && release.AssetUrl is not null && TagVersion(release.Tag) is { } v && v > Current;

    /// <summary>Downloads <paramref name="release"/> and puts its files in place of ours.</summary>
    public async Task ApplyAsync(ReleaseInfo release, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        if (IsBeta)
        {
            throw new ImportException(S("Beta test build: updates are off"));
        }

        if (release.AssetUrl is null)
        {
            throw new ImportException(S("Release {0} has no zip to download.", release.Tag));
        }

        if (GameFolder.AppImage is { } appImage)
        {
            await ApplyAppImageAsync(appImage, release, progress, cancel);
            return;
        }

        ImportTools.RequireSpace(folder.Root, release.AssetSize * 4);
        CleanLeftovers();
        try
        {
            await GitHubReleases.DownloadAsync(release.AssetUrl, Download,
                new ByteProgress(progress, S("Downloading {0}", release.Tag), release.AssetSize), cancel);
            progress.Report(new JobProgress(S("Unpacking the update"), null));
            List<string> files = await Task.Run(() => Unpack(cancel), cancel);
            progress.Report(new JobProgress(S("Replacing the program files"), null));
            Install(files);
        }
        finally
        {
            CleanLeftovers();
        }
    }

    /// <summary>
    /// The AppImage (to-do 346; user 2026-12-03: the updater replaces the .AppImage file itself): the release's
    /// .AppImage is downloaded next to ours (<c>&lt;file&gt;.download</c>, the same file system), checked (its size,
    /// an ELF file with the AppImage type 2 mark) and renamed over our file, which keeps its name, so a Steam
    /// shortcut or a menu entry still finds it. The running one goes on from the file it opened. Nothing else is
    /// touched: the data folder beside it stays as it is.
    /// </summary>
    private async Task ApplyAppImageAsync(string appImage, ReleaseInfo release, IProgress<JobProgress> progress,
                                          CancellationToken cancel)
    {
        string folderOfFile = Path.GetDirectoryName(appImage)!;
        ImportTools.RequireSpace(folderOfFile, release.AssetSize * 2);
        CleanLeftovers();
        try
        {
            await GitHubReleases.DownloadAsync(release.AssetUrl!, Download,
                new ByteProgress(progress, S("Downloading {0}", release.Tag), release.AssetSize), cancel);
            progress.Report(new JobProgress(S("Replacing the program files"), null));
            if (!IsAppImage(Download, release.AssetSize))
            {
                throw new ImportException(S("The update couldn't be unpacked, nothing was changed: {0}", release.AssetName ?? release.Tag));
            }

            try
            {
                if (OperatingSystem.IsLinux())
                {
                    const UnixFileMode run = UnixFileMode.UserExecute | UnixFileMode.GroupExecute | UnixFileMode.OtherExecute;
                    File.SetUnixFileMode(Download, File.GetUnixFileMode(appImage) | UnixFileMode.UserRead | run);
                }

                File.Move(Download, appImage, overwrite: true);     // rename(2): all or nothing
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                throw new ImportException(S("The program files couldn't be replaced, nothing was changed: {0}", e.Message));
            }
        }
        finally
        {
            CleanLeftovers();
        }
    }

    /// <summary>An AppImage of the right size: an ELF file with "AI" and type 2 at byte 8.</summary>
    private static bool IsAppImage(string path, long size)
    {
        try
        {
            using FileStream f = File.OpenRead(path);
            if (size > 0 && f.Length != size)
            {
                return false;
            }

            Span<byte> head = stackalloc byte[11];
            return f.Read(head) == head.Length && head[0] == 0x7F && head[1] == (byte)'E' && head[2] == (byte)'L'
                && head[3] == (byte)'F' && head[8] == (byte)'A' && head[9] == (byte)'I' && head[10] == 2;
        }
        catch (IOException)
        {
            return false;
        }
    }

    /// <summary>Starts the (new) launcher in this folder (the AppImage: its file); the caller then closes.</summary>
    public void Restart()
    {
        string program = GameFolder.AppImage ?? Path.Combine(folder.Root, GameFolder.LauncherName);
        var start = new ProcessStartInfo(program)
        {
            WorkingDirectory = Path.GetDirectoryName(program)!,
            UseShellExecute = false,
        };
        start.ArgumentList.Add("--updated");
        // Started full screen (to-do 143): the new one is too.
        if (Environment.GetCommandLineArgs().Contains("--fullscreen"))
        {
            start.ArgumentList.Add("--fullscreen");
        }
        Process.Start(start)?.Dispose();
    }

    /// <summary>
    /// Deletes what an update left: the old files (the old launcher's .exe once it has exited,
    /// so this retries for a while) and an interrupted download.
    /// </summary>
    public async Task CleanAfterUpdateAsync()
    {
        try
        {
            CleanLeftovers();
        }
        catch (IOException)
        {
            // Still in use; the next start removes it.
        }

        if (!File.Exists(CleanupList))
        {
            return;
        }

        List<string> left = [.. File.ReadAllLines(CleanupList).Where(l => l.Length > 0)];
        for (int attempt = 0; attempt < 20 && left.Count > 0; attempt++)
        {
            left.RemoveAll(TryDelete);
            if (left.Count > 0)
            {
                await Task.Delay(500);
            }
        }

        try
        {
            if (left.Count == 0)
            {
                File.Delete(CleanupList);
            }
            else
            {
                File.WriteAllLines(CleanupList, left);
            }
        }
        catch (IOException)
        {
            // Tried again at the next start.
        }
    }

    private void CleanLeftovers()
    {
        File.Delete(Download);
        ImportTools.RemoveFolder(Staging);
    }

    /// <summary>Unpacks the zip into <c>update.tmp\</c>; returns its files' relative paths.</summary>
    private List<string> Unpack(CancellationToken cancel)
    {
        List<string> files = [];
        if (!OperatingSystem.IsWindows())
        {
            UnpackTar(files, cancel);
        }
        else
        {
            UnpackZip(files, cancel);
        }

        foreach (string needed in Needed)
        {
            if (!files.Contains(needed, StringComparer.OrdinalIgnoreCase))
            {
                throw new ImportException(S("The update has no {0}.", needed));
            }
        }

        return files;
    }

    /// <summary>The release zip (Windows) into <c>update.tmp\</c>.</summary>
    private void UnpackZip(List<string> files, CancellationToken cancel)
    {
        try
        {
            using ZipArchive zip = ZipFile.OpenRead(Download);
            foreach (ZipArchiveEntry entry in zip.Entries)
            {
                cancel.ThrowIfCancellationRequested();
                string name = entry.FullName.Replace('\\', '/');
                if (name.EndsWith('/'))
                {
                    continue;
                }

                if (Protected.Any(p => name.StartsWith(p, StringComparison.OrdinalIgnoreCase)) || name.EndsWith(OldSuffix, StringComparison.OrdinalIgnoreCase))
                {
                    throw new ImportException(S("The update holds {0}, which an update never replaces.", name));
                }

                string path = ImportTools.SafePath(Staging, name)
                    ?? throw new ImportException(S("The update holds a file outside its folder ({0}).", name));
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                entry.ExtractToFile(path);
                files.Add(Path.GetRelativePath(Staging, path));
            }
        }
        catch (InvalidDataException e)
        {
            throw new ImportException(S("The update couldn't be unpacked, nothing was changed: {0}", e.Message));
        }
    }

    /// <summary>
    /// The Linux release's .tar.gz (native Linux, N3.12) into <c>update.tmp/</c>, with the same
    /// rules as the zip. .NET's own tar reader keeps each file's mode, so <c>conker</c> and
    /// <c>conker-launcher</c> stay executable; links and other special entries are refused. The
    /// tarball's own top folder (<c>conker-lr-recomp-linux-x64-&lt;version&gt;/</c>,
    /// scripts/package_linux.sh) is left out: its files go where the zip's do.
    /// </summary>
    private void UnpackTar(List<string> files, CancellationToken cancel)
    {
        try
        {
            string top = TarTopFolder(cancel);
            using FileStream file = File.OpenRead(Download);
            using GZipStream gzip = new(file, CompressionMode.Decompress);
            using System.Formats.Tar.TarReader tar = new(gzip);
            while (tar.GetNextEntry() is { } entry)
            {
                cancel.ThrowIfCancellationRequested();
                string name = TarName(entry);
                if (top.Length > 0 && name.StartsWith(top, StringComparison.Ordinal))
                {
                    name = name[top.Length..];
                }

                if (entry.EntryType is System.Formats.Tar.TarEntryType.Directory || name.Length == 0 || name.EndsWith('/'))
                {
                    continue;
                }

                if (entry.EntryType is not (System.Formats.Tar.TarEntryType.RegularFile or System.Formats.Tar.TarEntryType.V7RegularFile))
                {
                    throw new ImportException(S("The update couldn't be unpacked, nothing was changed: {0}", name));
                }

                if (Protected.Any(p => name.StartsWith(p, StringComparison.OrdinalIgnoreCase)) || name.EndsWith(OldSuffix, StringComparison.OrdinalIgnoreCase))
                {
                    throw new ImportException(S("The update holds {0}, which an update never replaces.", name));
                }

                string path = ImportTools.SafePath(Staging, name)
                    ?? throw new ImportException(S("The update holds a file outside its folder ({0}).", name));
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                entry.ExtractToFile(path, overwrite: false);
                files.Add(Path.GetRelativePath(Staging, path));
            }
        }
        catch (Exception e) when (e is InvalidDataException or FormatException)
        {
            throw new ImportException(S("The update couldn't be unpacked, nothing was changed: {0}", e.Message));
        }
    }

    /// <summary>An entry's name with forward slashes and without a leading <c>./</c>.</summary>
    private static string TarName(System.Formats.Tar.TarEntry entry)
    {
        string name = entry.Name.Replace('\\', '/');
        return name.StartsWith("./", StringComparison.Ordinal) ? name[2..] : name;
    }

    /// <summary>
    /// The one folder every file of the tarball is in (<c>"name/"</c>), or "" when a file sits at its
    /// top. A first pass over the names only (the download is small).
    /// </summary>
    private string TarTopFolder(CancellationToken cancel)
    {
        using FileStream file = File.OpenRead(Download);
        using GZipStream gzip = new(file, CompressionMode.Decompress);
        using System.Formats.Tar.TarReader tar = new(gzip);
        string? top = null;
        while (tar.GetNextEntry() is { } entry)
        {
            cancel.ThrowIfCancellationRequested();
            if (entry.EntryType is System.Formats.Tar.TarEntryType.Directory)
            {
                continue;
            }

            string name = TarName(entry);
            int slash = name.IndexOf('/', StringComparison.Ordinal);
            string first = slash > 0 ? name[..(slash + 1)] : "";
            if (first.Length == 0 || (top is not null && top != first))
            {
                return "";
            }

            top = first;
        }

        return top ?? "";
    }

    /// <summary>Moves the unpacked files in, renaming the ones they replace; all or nothing.</summary>
    private void Install(List<string> files)
    {
        List<(string Target, string? Old)> done = [];
        try
        {
            foreach (string file in files)
            {
                string target = Path.Combine(folder.Root, file);
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                string? old = null;
                if (File.Exists(target))
                {
                    old = FreeOldName(target);
                    File.Move(target, old);
                }

                done.Add((target, old));
                File.Move(Path.Combine(Staging, file), target);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // Put back what was replaced so far: the old version stays whole.
            for (int i = done.Count - 1; i >= 0; i--)
            {
                (string target, string? old) = done[i];
                TryDelete(target);
                if (old is not null && File.Exists(old))
                {
                    File.Move(old, target);
                }
            }

            throw new ImportException(S("The program files couldn't be replaced, nothing was changed: {0}", e.Message));
        }

        File.AppendAllLines(CleanupList, done.Where(d => d.Old is not null).Select(d => d.Old!));
    }

    // "conker.exe.update-old", or "...update-old2" while an older one is still in use.
    private static string FreeOldName(string target)
    {
        for (int n = 1; ; n++)
        {
            string old = target + OldSuffix + (n > 1 ? n.ToString(System.Globalization.CultureInfo.InvariantCulture) : "");
            if (!File.Exists(old) || TryDelete(old))
            {
                return old;
            }
        }
    }

    private static bool TryDelete(string path)
    {
        try
        {
            File.Delete(path);
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
