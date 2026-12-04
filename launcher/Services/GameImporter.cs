namespace ConkerLauncher.Services;

/// <summary>
/// Copies the player's Conker disc into <c>game\</c> (SPEC 9.3): a full disc image or an XISO,
/// a folder (picked by its <c>default.xbe</c>), a .zip/.7z/.rar holding either, or the Xbox
/// Store version's package (picked by its <c>DefaultPackage</c> or a <c>Data####</c> file).
/// </summary>
/// <remarks>
/// Everything is written to <c>game.import\</c> first and swapped in at the end, so a cancelled
/// or failed import leaves the old files as they were. A disc image inside an archive is
/// unpacked to <c>import.tmp\</c> first and deleted afterwards. Both live next to <c>game\</c>
/// (same drive, so the swap is a rename); leftovers from a crash are removed at start-up.
/// </remarks>
public sealed class GameImporter(GameFolder folder)
{
    private string Staging => Path.Combine(folder.Data, "game.import");

    private string TempDir => Path.Combine(folder.Data, "import.tmp");

    /// <summary>The types Import Files takes; <see cref="StorePackage.FileName"/> = the Xbox Store version's package.</summary>
    public static readonly string[] Extensions = [".iso", ".xiso", ".zip", ".7z", ".rar", ".xbe", StorePackage.FileName];

    /// <summary>Removes what an interrupted import left behind.</summary>
    public void CleanLeftovers()
    {
        ImportTools.RemoveFolder(Staging);
        ImportTools.RemoveFolder(TempDir);
    }

    /// <summary>Imports <paramref name="source"/>; returns what was imported ("PAL disc", "USA disc", "Xbox Store version").</summary>
    public Said Import(string source, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        CleanLeftovers();
        try
        {
            Said what = StorePackage.IsPackageName(source)
                ? FromPackage(source, progress, cancel)
                : (Path.GetExtension(source).ToLowerInvariant() switch
                {
                    ".xbe" => FromFolder(Path.GetDirectoryName(Path.GetFullPath(source))!, progress, cancel),
                    ".zip" or ".7z" or ".rar" => FromArchive(source, progress, cancel),
                    _ => FromDisc(source, progress, cancel),
                }) == "USA" ? S("USA disc") : S("PAL disc");
            progress.Report(new JobProgress(S("Finishing"), null));
            // Native Linux (N3.12): the game folds case itself, but the launcher's own check
            // (GameFolder.GameFilesImported) looks for default.xbe as written.
            if (!OperatingSystem.IsWindows() && ImportTools.FileIn(Staging, "default.xbe") is var xbe
                && Path.GetFileName(xbe) != "default.xbe" && File.Exists(xbe))
            {
                File.Move(xbe, Path.Combine(Staging, "default.xbe"));
            }

            ImportTools.Swap(Staging, folder.GameDir);
            return what;
        }
        finally
        {
            CleanLeftovers();
        }
    }

    private string FromDisc(string image, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        progress.Report(new JobProgress(S("Reading the disc image"), null));
        using XdvdfsImage disc = XdvdfsImage.Open(image)
            ?? throw new ImportException(S("{0} isn't an Xbox disc image.", Path.GetFileName(image)));
        List<XdvdfsEntry> entries = disc.ListAll();
        XdvdfsEntry xbe = entries.FirstOrDefault(e => !e.IsDirectory && e.Path.Equals("default.xbe", StringComparison.OrdinalIgnoreCase))
            ?? throw new ImportException(S("The disc image has no default.xbe: it isn't an Xbox game disc."));
        string region = XbeCheck.Require(disc.ReadAll(xbe));
        CopyEntries(disc, entries, false, progress, cancel);
        return region;
    }

    /// <summary>
    /// The Xbox Store version (to-do 37): the quick check of the package first (its files all
    /// there, the hash chain, three sampled groups), then every block hash-checked as the copy
    /// reads it. Any failure stops with one of the two approved messages and leaves <c>game\</c> as it was.
    /// </summary>
    private Said FromPackage(string pick, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        progress.Report(new JobProgress(S("Reading the Xbox Store version"), null));
        string header = StorePackage.HeaderFor(pick);
        if (!File.Exists(header))
        {
            throw new ImportException(GodPackageStream.PartMessage);
        }

        GodPackageStream package = GodPackageStream.Open(header);
        try
        {
            package.CheckSample();
            package.VerifyReads = true;
        }
        catch
        {
            package.Dispose();
            throw;
        }

        using XdvdfsImage image = XdvdfsImage.OpenPackage(package);
        List<XdvdfsEntry> entries = image.ListAll();
        XdvdfsEntry xbe = entries.FirstOrDefault(e => !e.IsDirectory && e.Path.Equals("default.xbe", StringComparison.OrdinalIgnoreCase))
            ?? throw new ImportException(GodPackageStream.DamagedMessage);
        string region = XbeCheck.Require(image.ReadAll(xbe));
        CopyEntries(image, entries, true, progress, cancel);

        // The copy as written: default.xbe still the same build.
        if (XbeCheck.Require(File.ReadAllBytes(Path.Combine(Staging, "default.xbe"))) != region)
        {
            throw new ImportException(GodPackageStream.DamagedMessage);
        }

        return S("Xbox Store version");
    }

    /// <summary>Copies every entry of <paramref name="source"/> (the Store version's package or a disc image) into the staging folder, after the free space check.</summary>
    private void CopyEntries(XdvdfsImage source, List<XdvdfsEntry> entries, bool package, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        long total = entries.Sum(e => e.Size);
        ImportTools.RequireSpace(folder.Data, total);
        Directory.CreateDirectory(Staging);
        ByteProgress bytes = new(progress, S("Copying the game files"), total);
        foreach (XdvdfsEntry entry in entries)
        {
            cancel.ThrowIfCancellationRequested();
            string path = ImportTools.SafePath(Staging, entry.Path)
                ?? throw new ImportException(package ? S("The package has a bad file name ({0}).", entry.Path)
                                                     : S("The disc image has a bad file name ({0}).", entry.Path));
            if (entry.IsDirectory)
            {
                Directory.CreateDirectory(path);
                continue;
            }

            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using FileStream output = new(path, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20);
            source.Copy(entry, output, bytes.Add, cancel);
        }
    }

    private string FromFolder(string source, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        char sep = Path.DirectorySeparatorChar;     // '\\' on Windows; '/' on native Linux (N3.12)
        string full = Path.GetFullPath(source).TrimEnd(sep) + sep;
        string own = Path.GetFullPath(folder.GameDir).TrimEnd(sep) + sep;
        if (full.StartsWith(own, OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal))
        {
            throw new ImportException(S("These are the imported files already. Pick the disc image or the folder you imported from."));
        }

        string region = XbeCheck.Require(File.ReadAllBytes(ImportTools.FileIn(source, "default.xbe")));
        List<FileInfo> files = [.. new DirectoryInfo(source).EnumerateFiles("*", SearchOption.AllDirectories)];
        long total = files.Sum(f => f.Length);
        ImportTools.RequireSpace(folder.Data, total);
        Directory.CreateDirectory(Staging);
        ByteProgress bytes = new(progress, S("Copying the game files"), total);
        foreach (FileInfo file in files)
        {
            cancel.ThrowIfCancellationRequested();
            string path = Path.Combine(Staging, Path.GetRelativePath(source, file.FullName));
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using FileStream input = new(file.FullName, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20);
            using FileStream output = new(path, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20);
            ImportTools.CopyStream(input, output, bytes, cancel);
        }

        return region;
    }

    private string FromArchive(string source, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        progress.Report(new JobProgress(S("Opening the archive"), null));
        using var archive = ImportTools.OpenArchive(source);
        List<(string Key, long Size)> files = ImportTools.ListFiles(archive);

        // A disc image inside: unpack it, then import it like any other image.
        if (files.FirstOrDefault(f => IsImage(f.Key)) is { Key: not null } image)
        {
            // Room for the unpacked image and the game files copied from it (at most its size).
            ImportTools.RequireSpace(folder.Data, image.Size * 2);
            string name = Path.GetFileName(image.Key);
            ImportTools.Extract(archive, TempDir, key => key == image.Key ? name : null,
                new ByteProgress(progress, S("Unpacking the disc image"), image.Size), cancel);
            return FromDisc(Path.Combine(TempDir, name), progress, cancel);
        }

        // A game folder inside: the files next to the shallowest default.xbe.
        (string Key, long Size) xbe = files
            .Where(f => Path.GetFileName(f.Key).Equals("default.xbe", StringComparison.OrdinalIgnoreCase))
            .OrderBy(f => f.Key.Count(c => c == '/'))
            .FirstOrDefault();
        if (xbe.Key is null)
        {
            throw new ImportException(S("{0} holds no disc image (.iso) and no default.xbe.", Path.GetFileName(source)));
        }

        string prefix = xbe.Key[..^"default.xbe".Length];
        ImportTools.RequireSpace(folder.Data, files.Where(f => f.Key.StartsWith(prefix, StringComparison.Ordinal)).Sum(f => f.Size));
        ImportTools.Extract(archive, Staging, key => key.StartsWith(prefix, StringComparison.Ordinal) ? key[prefix.Length..] : null,
            new ByteProgress(progress, S("Unpacking the game files"), files.Where(f => f.Key.StartsWith(prefix, StringComparison.Ordinal)).Sum(f => f.Size)),
            cancel);
        return XbeCheck.Require(File.ReadAllBytes(ImportTools.FileIn(Staging, "default.xbe")));
    }

    private static bool IsImage(string key) =>
        key.EndsWith(".iso", StringComparison.OrdinalIgnoreCase) || key.EndsWith(".xiso", StringComparison.OrdinalIgnoreCase);
}
