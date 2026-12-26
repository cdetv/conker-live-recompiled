using System.Globalization;

namespace ConkerLauncher.Services;

/// <summary>One automatic copy of a save (to-do 487): its save folder's name, when it was taken, where it is.</summary>
public sealed record SaveBackup(string Save, DateTime Time, string Dir);

/// <summary>
/// Automatic save backups (to-do 487, SPEC 9.3): the game keeps each save's last five states by itself in
/// <c>backups\auto\&lt;save folder&gt;\&lt;yyyy-MM-dd HHmmss&gt;\</c> (src/save_backups.c). The Files tab lists them
/// and puts one back; the save as it was then goes to <c>backups\</c> first, as a move between places does.
/// </summary>
public static class SaveBackups
{
    private const string TimeFormat = "yyyy-MM-dd HHmmss";

    /// <summary>The save folder's copies folder: &lt;user files&gt;\backups\auto.</summary>
    public static string AutoDir(string root) => Path.Combine(root, UserFiles.BackupsName, "auto");

    /// <summary>Every copy with its time in its name, newest first.</summary>
    public static List<SaveBackup> List(string root)
    {
        var list = new List<SaveBackup>();
        string auto = AutoDir(root);
        if (!Directory.Exists(auto))
        {
            return list;
        }

        foreach (string save in Directory.EnumerateDirectories(auto))
        {
            foreach (string copy in Directory.EnumerateDirectories(save))
            {
                if (DateTime.TryParseExact(Path.GetFileName(copy), TimeFormat, CultureInfo.InvariantCulture,
                                           DateTimeStyles.None, out DateTime t)
                    && Directory.EnumerateFiles(copy).Any())
                {
                    list.Add(new SaveBackup(Path.GetFileName(save), t, copy));
                }
            }
        }

        list.Sort((a, b) => b.Time != a.Time ? b.Time.CompareTo(a.Time) : string.CompareOrdinal(a.Save, b.Save));
        return list;
    }

    /// <summary>
    /// Puts the copy back as saves\&lt;save&gt;: the save there now is copied to backups\&lt;time&gt; before restore
    /// &lt;save&gt;\ first, then its files are replaced by the copy's. The game must be closed (the caller checks).
    /// </summary>
    public static void Restore(string root, SaveBackup backup)
    {
        string target = Path.Combine(root, "saves", backup.Save);
        if (Directory.Exists(target) && Directory.EnumerateFiles(target).Any())
        {
            string keep = Path.Combine(root, UserFiles.BackupsName,
                                       $"{DateTime.Now.ToString(TimeFormat, CultureInfo.InvariantCulture)} before restore {backup.Save}");
            Directory.CreateDirectory(keep);
            foreach (string f in Directory.GetFiles(target))
            {
                File.Copy(f, Path.Combine(keep, Path.GetFileName(f)), true);
            }
        }

        Directory.CreateDirectory(target);
        foreach (string f in Directory.GetFiles(target))
        {
            File.Delete(f);
        }

        foreach (string f in Directory.GetFiles(backup.Dir))
        {
            File.Copy(f, Path.Combine(target, Path.GetFileName(f)), true);
        }
    }
}
