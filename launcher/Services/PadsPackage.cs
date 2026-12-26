using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;

namespace ConkerLauncher.Services;

/// <summary>The context pads on this PC: which download (<c>full</c> or <c>256</c>) and its version.</summary>
public sealed record PadsInstalled(string Variant, string Version)
{
    public bool IsSmall => Variant == "256";
}

/// <summary>The two downloads as the newest release that has them offers them; either may be missing.</summary>
public sealed record PadsOffer(ReleaseInfo? Full, ReleaseInfo? Small);

/// <summary>
/// The context pads (to-do 464): an extra download, never in the release's zip (the user 2026-12-24: "leave the pads
/// out entirely"). One <c>.berri</c> package (a zip with a manifest, <c>berri.json</c>; the game reads it as it is,
/// src/berri_pack.c) in two forms, full colour (preselected) and 256 colours (a quarter of the size). Either is
/// installed as <c>textures\pads.berri</c>; its manifest says which it is.
/// </summary>
public sealed class PadsPackage(GameFolder folder)
{
    public const string FullName = "pads.berri";

    public const string SmallName = "pads-256.berri";

    /// <summary>Where the game looks for it (src/pad3d.c).</summary>
    public string FilePath => Path.Combine(TextureExport.TexturesFolder(folder), FullName);

    private string DownloadPath => FilePath + ".download";

    /// <summary>What is installed, or null (no file, or not a package).</summary>
    public PadsInstalled? Installed => ReadManifest(FilePath);

    /// <summary>
    /// The newest release that has each download. They are attached to a release only when they change, so every
    /// release is looked at, newest first. <c>CONKER_LAUNCHER_PADS_FEED</c>: another address answering in GitHub's
    /// "list releases" format (tests).
    /// </summary>
    public static async Task<PadsOffer> FindAsync(CancellationToken cancel)
    {
        string url = Environment.GetEnvironmentVariable("CONKER_LAUNCHER_PADS_FEED") is { Length: > 0 } feed
            ? feed
            : $"https://api.github.com/repos/{Updater.Repo}/releases?per_page=100";
        Dictionary<string, ReleaseInfo> found = await GitHubReleases.FindAssetsAsync(url, [FullName, SmallName], cancel);
        return new PadsOffer(found.GetValueOrDefault(FullName), found.GetValueOrDefault(SmallName));
    }

    /// <summary>Downloads a package beside its place, checks it and puts it in place (the old one stays until then).</summary>
    public async Task DownloadAndInstallAsync(ReleaseInfo release, IProgress<JobProgress> progress, CancellationToken cancel)
    {
        if (release.AssetUrl is null)
        {
            throw new ImportException(S("That release has no context pads to download."));
        }

        string dir = Path.GetDirectoryName(FilePath)!;
        Directory.CreateDirectory(dir);
        ImportTools.RequireSpace(dir, release.AssetSize);
        try
        {
            await GitHubReleases.DownloadAsync(release.AssetUrl, DownloadPath,
                new ByteProgress(progress, S("Downloading the context pads"), release.AssetSize), cancel);
            progress.Report(new JobProgress(S("Checking the download"), null));
            await Task.Run(() => Check(DownloadPath, release), cancel);
            File.Move(DownloadPath, FilePath, overwrite: true);
        }
        finally
        {
            File.Delete(DownloadPath);
        }
    }

    /// <summary>A download a closed launcher left behind.</summary>
    public void CleanLeftovers() => File.Delete(DownloadPath);

    public void Remove() => File.Delete(FilePath);

    // The whole file arrived (its size, GitHub's SHA-256 when the release gives one) and it is a package.
    private static void Check(string path, ReleaseInfo release)
    {
        if (release.AssetSize > 0 && new FileInfo(path).Length != release.AssetSize)
        {
            throw new ImportException(S("The download is incomplete. Try again."));
        }

        if (release.Digest is { } digest && digest.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase))
        {
            using FileStream file = File.OpenRead(path);
            string hash = Convert.ToHexString(SHA256.HashData(file));
            if (!hash.Equals(digest["sha256:".Length..], StringComparison.OrdinalIgnoreCase))
            {
                throw new ImportException(S("The download is damaged (its checksum doesn't match). Try again."));
            }
        }

        if (ReadManifest(path) is null)
        {
            throw new ImportException(S("The download isn't a context pads package."));
        }
    }

    private static PadsInstalled? ReadManifest(string path)
    {
        try
        {
            if (!File.Exists(path))
            {
                return null;
            }

            using ZipArchive zip = ZipFile.OpenRead(path);
            if (zip.GetEntry("berri.json") is not { } entry)
            {
                return null;
            }

            using Stream stream = entry.Open();
            using JsonDocument json = JsonDocument.Parse(stream);
            JsonElement root = json.RootElement;
            return new PadsInstalled(Text(root, "variant") ?? "full", Text(root, "version") ?? "");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
        {
            return null;
        }
    }

    private static string? Text(JsonElement root, string name) =>
        root.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;
}
