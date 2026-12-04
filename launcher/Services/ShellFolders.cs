using System.Runtime.InteropServices;

namespace ConkerLauncher.Services;

/// <summary>
/// What .NET doesn't give the file browser (to-do 122): the Downloads folder (no
/// <see cref="Environment.SpecialFolder"/> for it) and Explorer's name order ("disc 2"
/// before "disc 10").
/// </summary>
public static class ShellFolders
{
    private static readonly Guid DownloadsId = new("374DE290-123F-4565-9164-39C4925E467B");

    /// <summary>The user's Downloads folder (where Windows has it, moved or not), or null.</summary>
    public static string? Downloads
    {
        get
        {
            if (!OperatingSystem.IsWindows())
            {
                // Native Linux (N3.12): the desktop's Downloads folder (XDG).
                return OperatingSystem.IsLinux() ? LinuxDesktop.UserDir("DOWNLOAD", "Downloads") : null;
            }

            Guid id = DownloadsId;
            if (SHGetKnownFolderPath(ref id, 0, 0, out nint path) != 0)
            {
                Marshal.FreeCoTaskMem(path);
                return null;
            }

            try
            {
                return Marshal.PtrToStringUni(path);
            }
            finally
            {
                Marshal.FreeCoTaskMem(path);
            }
        }
    }

    /// <summary>Explorer's order: numbers inside names compare as numbers, case ignored.</summary>
    public static int CompareNames(string a, string b) =>
        OperatingSystem.IsWindows() ? StrCmpLogicalW(a, b) : CompareNatural(a, b);

    /// <summary>
    /// Explorer's order without Windows (native Linux, N3.12; Linux file managers sort so too): runs of
    /// digits compare as numbers ("disc 2" before "disc 10"), the rest by letter, case ignored.
    /// </summary>
    private static int CompareNatural(string a, string b)
    {
        int i = 0, j = 0;
        while (i < a.Length && j < b.Length)
        {
            if (char.IsAsciiDigit(a[i]) && char.IsAsciiDigit(b[j]))
            {
                int si = i, sj = j;
                while (i < a.Length && char.IsAsciiDigit(a[i]))
                {
                    i++;
                }

                while (j < b.Length && char.IsAsciiDigit(b[j]))
                {
                    j++;
                }

                ReadOnlySpan<char> x = a.AsSpan(si, i - si).TrimStart('0'), y = b.AsSpan(sj, j - sj).TrimStart('0');
                int byNumber = x.Length != y.Length ? x.Length.CompareTo(y.Length) : x.SequenceCompareTo(y);
                if (byNumber != 0)
                {
                    return byNumber;
                }

                continue;
            }

            int byLetter = char.ToUpperInvariant(a[i]).CompareTo(char.ToUpperInvariant(b[j]));
            if (byLetter != 0)
            {
                return byLetter;
            }

            i++;
            j++;
        }

        int byLength = (a.Length - i).CompareTo(b.Length - j);
        return byLength != 0 ? byLength : string.CompareOrdinal(a, b);
    }

    [DllImport("shell32.dll")]
    private static extern int SHGetKnownFolderPath(ref Guid id, uint flags, nint token, out nint path);

    [DllImport("shlwapi.dll", CharSet = CharSet.Unicode)]
    private static extern int StrCmpLogicalW(string a, string b);
}
