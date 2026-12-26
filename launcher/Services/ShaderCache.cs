using System.Text.RegularExpressions;

namespace ConkerLauncher.Services;

/// <summary>What the last "Precompile Shaders" run wrote (shader_cache\precompiled.ini).</summary>
/// <param name="Version">The game version that ran it (the cache keys change with the game's shader code).</param>
/// <param name="Date">When it ended, as the game wrote it (local time, yyyy-MM-dd HH:mm).</param>
/// <param name="Finished">It ran to the end (not stopped with Esc or the window closed).</param>
/// <param name="ResumeWhere">A stopped run: where the next one continues ("level 12 of 47", "chapter 3 of 9"); null otherwise.</param>
public sealed record PrecompileResult(Version? Version, string Date, bool Finished, int Levels, int Chapters, int Seconds,
                                      Said? ResumeWhere);

/// <summary>
/// The game's shader cache in the user files (SPEC 9.3 Files tab, to-do 25): Precompile Shaders
/// starts <c>conker.exe --precompile-shaders</c>, which runs every level and chapter behind a
/// progress screen to fill it, then writes <c>precompiled.ini</c> beside it. A stopped run
/// continues where it was the next time (same version); Delete Shaders empties the cache.
/// </summary>
public static partial class ShaderCache
{
    public static string Folder => Path.Combine(SaveFolder.Root, "shader_cache");

    public static string ResultFile => Path.Combine(Folder, "precompiled.ini");

    /// <summary>A cache file's name, as the game writes them: 16 hex digits, .vso or .cso.</summary>
    [GeneratedRegex(@"^[0-9A-Fa-f]{16}\.(vso|cso)$")]
    private static partial Regex CacheName();

    /// <summary>The two packed files most of the cache is in: "SPK1", then how many shaders (toolkit shader_pack.c).</summary>
    private static readonly string[] Packs = ["vso.pack", "cso.pack"];

    private static int PackCount(string file)
    {
        using BinaryReader r = new(File.OpenRead(file));
        return r.BaseStream.Length >= 8 && r.ReadUInt32() == 0x314B5053 ? (int)Math.Min(r.ReadUInt32(), 1_000_000) : 0;
    }

    /// <summary>The last run's result; null when none ran (or the file can't be read).</summary>
    public static PrecompileResult? ReadResult()
    {
        try
        {
            if (!File.Exists(ResultFile))
            {
                return null;
            }

            Dictionary<string, string> values = new(StringComparer.OrdinalIgnoreCase);
            foreach (string line in File.ReadLines(ResultFile))
            {
                int eq = line.IndexOf('=');
                if (eq > 0 && !line.TrimStart().StartsWith(';'))
                {
                    values[line[..eq].Trim()] = line[(eq + 1)..].Trim();
                }
            }

            // A beta build's "1.0.0b1" (to-do 414) as its numbers, as Updater.Current
            Version? version = values.TryGetValue("version", out string? v) ? Updater.NumberPart(v) : null;
            bool finished = values.GetValueOrDefault("result", "").StartsWith("done", StringComparison.OrdinalIgnoreCase);
            Said? where = finished ? null : values.GetValueOrDefault("resume") switch
            {
                "levels" => S("level {0} of 47", Number(values, "resume_levels")),
                "chapters" => Number(values, "resume_chapter") >= 9
                    ? S("the very end")
                    : S("chapter {0} of 9", Number(values, "resume_chapter") + 1),
                // to-do 313: the multiplayer maps after the chapters (resume_mpmap = the total: only the end left)
                "mpmaps" => Number(values, "resume_mpmap") >= Number(values, "mp_maps_total")
                    ? S("the very end")
                    : S("multiplayer map {0} of {1}", Number(values, "resume_mpmap") + 1,
                        Number(values, "mp_maps_total")),
                _ => null,
            };
            return new PrecompileResult(
                version,
                values.GetValueOrDefault("date", ""),
                finished,
                Number(values, "levels"),
                Number(values, "chapters"),
                Number(values, "seconds"),
                where);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    /// <summary>Any compiled shader or a result file in the cache.</summary>
    public static bool HasFiles()
    {
        try
        {
            return Directory.Exists(Folder)
                   && (File.Exists(ResultFile)
                       || Packs.Any(p => File.Exists(Path.Combine(Folder, p)))
                       || Directory.EnumerateFiles(Folder).Any(f => CacheName().IsMatch(Path.GetFileName(f))));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>
    /// Delete Shaders: every .vso / .cso the game wrote, its two packed files and precompiled.ini
    /// (nothing else in the folder). Returns how many shader files went; throws if one could not be deleted.
    /// </summary>
    public static int Delete()
    {
        if (!Directory.Exists(Folder))
        {
            return 0;
        }

        int n = 0;
        foreach (string file in Directory.EnumerateFiles(Folder).ToList())
        {
            if (CacheName().IsMatch(Path.GetFileName(file)))
            {
                File.Delete(file);
                n++;
            }
        }

        foreach (string pack in Packs.Select(p => Path.Combine(Folder, p)).Where(File.Exists))
        {
            int held = PackCount(pack);
            File.Delete(pack);
            n += held;
        }

        File.Delete(ResultFile);
        return n;
    }

    private static int Number(Dictionary<string, string> values, string key) =>
        values.TryGetValue(key, out string? s) && int.TryParse(s, out int n) ? n : 0;
}
