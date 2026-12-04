using System.Globalization;
using System.Security;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ConkerLauncher.Services;

namespace ConkerLauncher.ViewModels;

/// <summary>
/// A row of the file browser's list: a folder or a file, or <see cref="IsUp"/>: the ".." row at
/// the top that goes up one folder (to-do 268), <see cref="FullPath"/> = the folder above.
/// </summary>
public sealed record BrowserEntry(string Name, string FullPath, bool IsFolder, long Size, DateTime Modified, bool Matches,
    bool IsUp = false)
{
    public string SizeText => IsFolder ? "" : FileBrowserViewModel.SizeText(Size);

    public string DateText => IsUp ? "" : Modified.ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture);

    public string? Tip => IsUp ? T("Up one folder") : null;

    /// <summary>A file this choice doesn't take (listed with "Show all files"): drawn dimmed.</summary>
    public bool IsOther => !IsFolder && !Matches;

    public override string ToString() => Name;
}

public enum PlaceKind
{
    Launcher,
    Recent,
    Folder,
    Drive,
}

/// <summary>A Places row: the launcher's folder, a recent folder, Desktop / Downloads / Documents, a drive.</summary>
public sealed record BrowserPlace(string Label, string Path, string? Detail, PlaceKind Kind)
{
    public override string ToString() => Label;
}

/// <summary>Where an address typed or pasted into the browser leads: a folder, a file, or why neither.</summary>
public sealed record AddressTarget(string? Folder, string? File, string? Error);

/// <summary>
/// The launcher's own file browser (to-do 122, SPEC 9.3): one per file choice (import the
/// game, add the decensor patch), opened by <c>MainWindow.PickFileAsync</c> in place of the
/// Windows Open dialog. Opens in the launcher's own folder; Places down the side; folders
/// first, then the files this choice takes (X / "Show all files": every file); an address
/// field; files dropped from Explorer. <see cref="Result"/> is the chosen file, or null.
/// Its words are said when they are made (<c>T()</c>, to-do 289): the Settings tab, where the
/// language changes, can't be reached while a browser is open.
/// </summary>
/// <remarks>
/// Folders are read on a background task; a newer open wins over a slow older one (network
/// drives). Hidden and system entries are skipped. A game folder is picked by its
/// <c>default.xbe</c> (no other <c>.xbe</c> counts), the Xbox Store version by its
/// <c>DefaultPackage</c> or a <c>Data####</c> file (<see cref="StorePackage"/>). The folder a
/// file is picked from goes to <see cref="LauncherPrefs.RecentFolders"/>.
/// </remarks>
public sealed partial class FileBrowserViewModel : ObservableObject
{
    private const string GameXbe = "default.xbe";

    private readonly TaskCompletionSource<string?> result = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly Func<Task<string?>>? windowsDialog;
    private List<BrowserEntry> all = [];
    private int loadId;

    /// <param name="title">What to choose, shown at the top.</param>
    /// <param name="filterName">The types taken, in words (the error lines use it).</param>
    /// <param name="extensions">The types taken: <c>.iso</c> or <c>*.iso</c>.</param>
    /// <param name="startFolder">Where the browser opens: the launcher's own folder.</param>
    /// <param name="windowsDialog">"Windows dialog...": the old Open dialog, its file or null.</param>
    public FileBrowserViewModel(string title, string filterName, IReadOnlyList<string> extensions, string startFolder,
        Func<Task<string?>>? windowsDialog = null)
    {
        Title = title;
        FilterName = filterName;
        Extensions = [.. extensions.Select(e => e.TrimStart('*').ToLowerInvariant())];
        StartFolder = startFolder;
        this.windowsDialog = windowsDialog;
    }

    public string Title { get; }

    public string FilterName { get; }

    public IReadOnlyList<string> Extensions { get; }

    public string StartFolder { get; }

    /// <summary>The chosen file's full path, or null when cancelled.</summary>
    public Task<string?> Result => result.Task;

    public bool CanUseWindowsDialog => windowsDialog is not null;

    /// <summary>The folder listed, or null before the first one opened.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanGoUp))]
    [NotifyCanExecuteChangedFor(nameof(GoUpCommand))]
    public partial string? CurrentFolder { get; set; }

    /// <summary>A folder above the one listed (not at a drive's top): the ".." row and the up button.</summary>
    public bool CanGoUp => ParentOf(CurrentFolder) is not null;

    /// <summary>The address field: the current folder, or what the player typed or pasted.</summary>
    [ObservableProperty]
    public partial string AddressText { get; set; } = "";

    [ObservableProperty]
    public partial IReadOnlyList<BrowserEntry> Entries { get; set; } = [];

    [ObservableProperty]
    public partial BrowserEntry? SelectedEntry { get; set; }

    [ObservableProperty]
    public partial IReadOnlyList<BrowserPlace> Places { get; set; } = [];

    /// <summary>The Places row for the folder listed, if it is one (shown lit).</summary>
    [ObservableProperty]
    public partial BrowserPlace? CurrentPlace { get; private set; }

    /// <summary>Every file, not only the ones this choice takes (X on the pad).</summary>
    [ObservableProperty]
    public partial bool ShowAllFiles { get; set; }

    /// <summary>A folder is being read (shown as "Reading..." once it takes a moment).</summary>
    [ObservableProperty]
    public partial bool IsReading { get; set; }

    /// <summary>The line under the list: why something didn't work, or null.</summary>
    [ObservableProperty]
    public partial string? Message { get; set; }

    /// <summary>What an empty list says: an empty folder, or no file of the types taken.</summary>
    [ObservableProperty]
    public partial string? EmptyText { get; set; }

    partial void OnShowAllFilesChanged(bool value) => ApplyFilter(SelectedEntry?.Name);

    partial void OnCurrentFolderChanged(string? value) => UpdateCurrentPlace();

    partial void OnPlacesChanged(IReadOnlyList<BrowserPlace> value) => UpdateCurrentPlace();

    private void UpdateCurrentPlace() =>
        CurrentPlace = CurrentFolder is { } folder ? Places.FirstOrDefault(p => SamePath(p.Path, folder)) : null;

    /// <summary>Opens the start folder and fills Places (on a background task: a sleeping network drive can take seconds).</summary>
    public async Task StartAsync()
    {
        Task<List<BrowserPlace>> places = Task.Run(() => BuildPlaces(StartFolder, LauncherPrefs.RecentFolders));
        await OpenFolderAsync(StartFolder);
        Places = await places;
    }

    /// <summary>Lists a folder; <paramref name="select"/> = the entry to select (the folder just left). False: not opened (Message says why).</summary>
    public async Task<bool> OpenFolderAsync(string path, string? select = null)
    {
        int id = ++loadId;
        IsReading = true;
        try
        {
            IReadOnlyList<string> extensions = Extensions;
            List<BrowserEntry> list = await Task.Run(() => Read(path, extensions));
            if (id != loadId)
            {
                return false;
            }

            all = list;
            CurrentFolder = path;
            AddressText = path;
            Message = null;
            ApplyFilter(select);
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or SecurityException
                                      or ArgumentException or NotSupportedException)
        {
            if (id == loadId)
            {
                Message = T("Can't open {0}: {1}", path, Reason(e));
                AddressText = CurrentFolder ?? "";
            }

            return false;
        }
        finally
        {
            if (id == loadId)
            {
                IsReading = false;
            }
        }
    }

    /// <summary>Up one folder, selecting the one left. False at a drive's top (the pad goes to Places then).</summary>
    public async Task<bool> UpAsync()
    {
        if (CurrentFolder is null || ParentOf(CurrentFolder) is not { } parent)
        {
            return false;
        }

        return await OpenFolderAsync(parent, Path.GetFileName(Path.TrimEndingDirectorySeparator(CurrentFolder)));
    }

    /// <summary>The up button beside the address field (mouse and touch; to-do 268).</summary>
    [RelayCommand(CanExecute = nameof(CanGoUp))]
    private async Task GoUpAsync() => await UpAsync();

    /// <summary>The address field's Enter: a folder opens, a file opens its folder with the file selected.</summary>
    [RelayCommand]
    public async Task GoToAddressAsync()
    {
        AddressTarget target = ResolveAddress(AddressText, CurrentFolder);
        if (target.Error is { } error)
        {
            Message = error;
            return;
        }

        if (target.Folder is { } folder)
        {
            await OpenFolderAsync(folder, target.File is { } file ? Path.GetFileName(file) : null);
        }
    }

    /// <summary>A or Enter or a double-click on a row: ".." goes up, a folder opens, a file of the types taken is chosen.</summary>
    public async Task ActivateAsync(BrowserEntry entry)
    {
        if (entry.IsUp)
        {
            await UpAsync();
        }
        else if (entry.IsFolder)
        {
            await OpenFolderAsync(entry.FullPath);
        }
        else if (entry.Matches)
        {
            Pick(entry.FullPath);
        }
        else
        {
            Message = T("{0} isn't one of these: {1}.", entry.Name, FilterName);
        }
    }

    public Task<bool> OpenPlaceAsync(BrowserPlace place) => OpenFolderAsync(place.Path);

    [RelayCommand]
    private async Task ChooseAsync()
    {
        if (SelectedEntry is { } entry)
        {
            await ActivateAsync(entry);
        }
        else
        {
            Message = T("Select a file first: {0}.", FilterName);
        }
    }

    [RelayCommand]
    private void Cancel() => result.TrySetResult(null);

    [RelayCommand]
    private void ToggleShowAll() => ShowAllFiles = !ShowAllFiles;

    [RelayCommand]
    private async Task UseWindowsDialogAsync()
    {
        if (windowsDialog is not null && await windowsDialog() is { } file)
        {
            Pick(file);
        }
    }

    /// <summary>
    /// Files dropped from Explorer: the first of a type taken is chosen; a dropped folder with
    /// the game's <c>default.xbe</c> is chosen by it (when this choice takes the game), another
    /// folder opens here. False: nothing taken (Message says why).
    /// </summary>
    public async Task<bool> DropAsync(IReadOnlyList<string> paths)
    {
        if (DropTarget(paths) is { } file)
        {
            Pick(file);
            return true;
        }

        if (paths.FirstOrDefault(Directory.Exists) is { } folder)
        {
            await OpenFolderAsync(folder);
            return false;
        }

        Message = DropProblem(paths);
        return false;
    }

    /// <summary>What a drop of these paths would choose, or null (the cursor shows "not allowed" then).</summary>
    public string? DropTarget(IReadOnlyList<string> paths) => DropTarget(paths, Extensions);

    /// <summary>Why a drop of these paths isn't taken (shown while it hovers).</summary>
    public string DropProblem(IReadOnlyList<string> paths) => DropProblem(paths, FilterName);

    /// <summary>Why a drop isn't taken, for a choice that takes <paramref name="filterName"/> (the Welcome pop-up's too).</summary>
    public static string DropProblem(IReadOnlyList<string> paths, string filterName) => paths.Count switch
    {
        0 => T("Only files can be dropped here."),
        1 => T("{0} isn't one of these: {1}.", Path.GetFileName(Path.TrimEndingDirectorySeparator(paths[0])), filterName),
        _ => T("None of the {0} items is one of these: {1}.", paths.Count, filterName),
    };

    /// <summary>
    /// A drag hovering that the browser won't take: why, shown in place of the hint line ("or
    /// drag a file here"); no drop event follows a refused drag, so this is the only message.
    /// </summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HintText), nameof(HintIsProblem))]
    public partial string? DragProblem { get; set; }

    public string HintText => DragProblem ?? T("or drag a file here");

    public bool HintIsProblem => DragProblem is not null;

    /// <summary>Would the browser take a drop of these paths: a file it takes, a game folder, or a folder to open.</summary>
    public bool TakesDrop(IReadOnlyList<string> paths) => DropTarget(paths) is not null || paths.Any(Directory.Exists);

    /// <summary>
    /// The first path of a type taken, a dropped game folder's <c>default.xbe</c>, or a dropped
    /// folder's Xbox Store version package (its <c>DefaultPackage</c>, when the choice takes it); null if none.
    /// </summary>
    public static string? DropTarget(IReadOnlyList<string> paths, IReadOnlyList<string> extensions)
    {
        foreach (string p in paths)
        {
            if (File.Exists(p) && Matches(p, extensions))
            {
                return p;
            }

            if (!Directory.Exists(p))
            {
                continue;
            }

            if (extensions.Contains(".xbe") && Path.Combine(p, GameXbe) is var xbe && File.Exists(xbe))
            {
                return xbe;
            }

            if (StorePackage.Takes(extensions) && StorePackage.Find(p) is { } package)
            {
                return package;
            }
        }

        return null;
    }

    /// <summary>
    /// A file of a type taken (by its name: an <c>.xbe</c> only as <c>default.xbe</c>; the Store
    /// package as <c>DefaultPackage</c> or a <c>Data####</c> in <c>DefaultPackage.data</c>).
    /// </summary>
    public static bool Matches(string path, IReadOnlyList<string> extensions)
    {
        string name = Path.GetFileName(path);
        string ext = Path.GetExtension(name).ToLowerInvariant();
        return (extensions.Contains(ext) && (ext != ".xbe" || name.Equals(GameXbe, StringComparison.OrdinalIgnoreCase)))
            || (StorePackage.Takes(extensions) && StorePackage.IsPackageName(path));
    }

    /// <summary>
    /// An address typed or pasted: quotes from Explorer's "Copy as path" and a <c>file:</c>
    /// link taken off, <c>%VARIABLES%</c> expanded, a bare drive letter = its top, a relative
    /// path from <paramref name="relativeTo"/>.
    /// </summary>
    public static AddressTarget ResolveAddress(string text, string? relativeTo)
    {
        string t = text.Trim();
        if (t.Length >= 2 && t[0] == '"' && t[^1] == '"')
        {
            t = t[1..^1].Trim();
        }

        if (t.StartsWith("file:", StringComparison.OrdinalIgnoreCase)
            && Uri.TryCreate(t, UriKind.Absolute, out Uri? uri) && uri.IsFile)
        {
            t = uri.LocalPath;
        }

        t = Environment.ExpandEnvironmentVariables(t);
        // Native Linux (N3.12): "~" and "~/..." are the home folder, as in a shell.
        if (!OperatingSystem.IsWindows() && (t == "~" || t.StartsWith("~/", StringComparison.Ordinal)))
        {
            t = LinuxDesktop.Home + t[1..];
        }

        if (t.Length == 0)
        {
            return new(null, null, T("Type or paste a folder or a file, then press Enter."));
        }

        if (t.Length == 2 && char.IsAsciiLetter(t[0]) && t[1] == ':')
        {
            t += Path.DirectorySeparatorChar;
        }

        string full;
        try
        {
            full = relativeTo is not null && !Path.IsPathFullyQualified(t) ? Path.GetFullPath(t, relativeTo) : Path.GetFullPath(t);
        }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException or SecurityException)
        {
            return new(null, null, T("\"{0}\" isn't a folder or file path.", t));
        }

        if (Directory.Exists(full))
        {
            return new(full, null, null);
        }

        if (File.Exists(full))
        {
            return new(Path.GetDirectoryName(full), full, null);
        }

        return new(null, null, T("Can't find {0}.", full));
    }

    /// <summary>Bytes as Explorer shows them (1 KB = 1,024 bytes); the units as the language writes them (Ko in French).</summary>
    public static string SizeText(long bytes) => bytes switch
    {
        < 1024 => T("{0} bytes", bytes),
        < 1024 * 1024 => T("{0:0} KB", Math.Ceiling(bytes / 1024.0)),
        < 1024L * 1024 * 1024 => T("{0:0.0} MB", bytes / (1024.0 * 1024)),
        < 1024L * 1024 * 1024 * 1024 => T("{0:0.0} GB", bytes / (1024.0 * 1024 * 1024)),
        _ => T("{0:0.0} TB", bytes / (1024.0 * 1024 * 1024 * 1024)),
    };

    /// <summary>
    /// Places, top to bottom: the launcher's folder, recent folders (still there), Desktop,
    /// Downloads, Documents, the drives that are ready (name, free space).
    /// </summary>
    public static List<BrowserPlace> BuildPlaces(string launcherFolder, IReadOnlyList<string> recent)
    {
        List<BrowserPlace> places = [new(T("Launcher folder"), launcherFolder, launcherFolder, PlaceKind.Launcher)];
        foreach (string folder in recent)
        {
            if (!SamePath(folder, launcherFolder) && Directory.Exists(folder))
            {
                string name = Path.GetFileName(Path.TrimEndingDirectorySeparator(folder));
                places.Add(new(name.Length > 0 ? name : folder, folder, folder, PlaceKind.Recent));
            }
        }

        (string Label, string? Path)[] folders = OperatingSystem.IsWindows()
            ? [
                (T("Desktop"), Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory)),
                (T("Downloads"), ShellFolders.Downloads),
                (T("Documents"), Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)),
            ]
            // Native Linux (N3.12): the home folder first, then the desktop's own folders (XDG user dirs).
            : [
                (T("Home"), LinuxDesktop.Home),
                (T("Desktop"), LinuxDesktop.UserDir("DESKTOP", "Desktop")),
                (T("Downloads"), ShellFolders.Downloads),
                (T("Documents"), LinuxDesktop.UserDir("DOCUMENTS", "Documents")),
            ];
        foreach ((string label, string? path) in folders)
        {
            if (!string.IsNullOrEmpty(path) && Directory.Exists(path)
                && (OperatingSystem.IsWindows() || !places.Any(p => SamePath(p.Path, path))))
            {
                places.Add(new(label, path, path, PlaceKind.Folder));
            }
        }

        if (!OperatingSystem.IsWindows())
        {
            places.AddRange(LinuxDrives());
            return places;
        }

        foreach (DriveInfo drive in DriveInfo.GetDrives())
        {
            try
            {
                if (!drive.IsReady)
                {
                    continue;
                }

                string letter = drive.Name.TrimEnd(Path.DirectorySeparatorChar);
                string kind = drive.DriveType switch
                {
                    DriveType.Fixed => T("Local Disk"),
                    DriveType.Removable => T("USB Drive"),
                    DriveType.Network => T("Network Drive"),
                    DriveType.CDRom => T("Disc Drive"),
                    _ => T("Drive"),
                };
                string name = drive.VolumeLabel is { Length: > 0 } label ? label : kind;
                places.Add(new($"{name} ({letter})", drive.RootDirectory.FullName,
                    T("{0} free of {1}", SizeText(drive.AvailableFreeSpace), SizeText(drive.TotalSize)), PlaceKind.Drive));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or SecurityException)
            {
                // A drive that went away while asked: left out.
            }
        }

        return places;
    }

    /// <summary>
    /// Native Linux (N3.12): the mount points a player keeps files on (<see cref="LinuxDesktop.IsPlace"/>),
    /// named by their kind and folder ("Local Disk (/)", "Local Disk (/run/media/deck/SD)"), with free space.
    /// </summary>
    private static List<BrowserPlace> LinuxDrives()
    {
        List<BrowserPlace> drives = [];
        foreach (DriveInfo drive in DriveInfo.GetDrives())
        {
            try
            {
                if (!LinuxDesktop.IsPlace(drive) || !drive.IsReady)
                {
                    continue;
                }

                string kind = drive.DriveType switch
                {
                    DriveType.Fixed => T("Local Disk"),
                    DriveType.Removable => T("USB Drive"),
                    DriveType.Network => T("Network Drive"),
                    DriveType.CDRom => T("Disc Drive"),
                    _ => T("Drive"),
                };
                drives.Add(new($"{kind} ({drive.Name})", drive.RootDirectory.FullName,
                    T("{0} free of {1}", SizeText(drive.AvailableFreeSpace), SizeText(drive.TotalSize)), PlaceKind.Drive));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or SecurityException)
            {
                // A drive that went away while asked: left out.
            }
        }

        return drives;
    }

    private static List<BrowserEntry> Read(string path, IReadOnlyList<string> extensions)
    {
        DirectoryInfo dir = new(path);
        if (!dir.Exists)
        {
            throw new DirectoryNotFoundException();
        }

        // Not IgnoreInaccessible: without recursion it only hides that the folder itself can't
        // be read, which then looked like an empty folder.
        EnumerationOptions options = new()
        {
            IgnoreInaccessible = false,
            AttributesToSkip = FileAttributes.Hidden | FileAttributes.System,
        };
        List<BrowserEntry> list = [];
        foreach (FileSystemInfo info in dir.EnumerateFileSystemInfos("*", options))
        {
            bool folder = info is DirectoryInfo;
            list.Add(new(info.Name, info.FullName, folder, folder ? 0 : ((FileInfo)info).Length, info.LastWriteTime,
                !folder && Matches(info.FullName, extensions)));
        }

        list.Sort((a, b) => a.IsFolder != b.IsFolder ? (a.IsFolder ? -1 : 1) : ShellFolders.CompareNames(a.Name, b.Name));
        return list;
    }

    private void ApplyFilter(string? select)
    {
        List<BrowserEntry> shown = ShowAllFiles ? all : [.. all.Where(e => e.IsFolder || e.Matches)];
        // ".." first whenever there is a folder above (to-do 268); the empty text still means the folder's own rows.
        Entries = ParentOf(CurrentFolder) is { } parent
            ? [new BrowserEntry("..", parent, IsFolder: true, 0, default, Matches: false, IsUp: true), .. shown]
            : shown;
        SelectedEntry = select is null ? null      // ".." too (no real entry has that name): X keeps it selected
            : Entries.FirstOrDefault(e => e.Name.Equals(select, StringComparison.OrdinalIgnoreCase));
        EmptyText = shown.Count > 0 ? null
            : all.Count > 0 ? T("This folder holds none of these: {0}.", FilterName)
            : T("This folder is empty.");
    }

    /// <summary>The folder above <paramref name="folder"/>, or null at a drive's top (or before one is listed).</summary>
    private static string? ParentOf(string? folder) =>
        string.IsNullOrEmpty(folder) ? null : Directory.GetParent(folder)?.FullName;

    private void Pick(string file)
    {
        if (Path.GetDirectoryName(file) is { Length: > 0 } folder)
        {
            LauncherPrefs.AddRecentFolder(folder);
        }

        result.TrySetResult(file);
    }

    private static string Reason(Exception e) => e switch
    {
        UnauthorizedAccessException or SecurityException when !OperatingSystem.IsWindows() => T("Linux doesn't allow reading it."),
        UnauthorizedAccessException or SecurityException => T("Windows doesn't allow reading it."),
        DirectoryNotFoundException => T("it isn't there (any more)."),
        _ => e.Message,
    };

    // Native Linux (N3.12): names are case-sensitive there.
    private static bool SamePath(string a, string b) =>
        string.Equals(Path.TrimEndingDirectorySeparator(a), Path.TrimEndingDirectorySeparator(b),
            OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal);
}
