using System.ComponentModel;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;

namespace ConkerLauncher.Services;

/// <summary>
/// The Windows Firewall rule LAN play (System Link, online play MP-3; to-do 66) needs: an inbound
/// allow rule for conker.exe on UDP 3074-3081, Private and Domain networks. Without it, Windows asks
/// the first time the game picks System Link; allowing there needs admin, and Cancel makes block
/// rules that win over any allow rule and stay. So the launcher explains and asks Windows once
/// (one UAC "Yes"), re-starting itself elevated with <c>--firewall add &lt;exe&gt;</c> (the UAC
/// screen names the launcher, not a command prompt). No new dependency: Windows' own netsh.
/// <para>
/// The rule's name carries a hash of the game's full path, so whether this conker.exe has its rule
/// is one netsh call's exit code: netsh's output is in the PC's language and code page and is
/// never parsed. A moved game folder needs the rule again (the launcher shows it as missing).
/// Under Wine / Proton there is no Windows firewall: <see cref="Applies"/> is false.
/// </para>
/// </summary>
public static class Firewall
{
    public const string Ports = "3074-3081";
    private const string NamePrefix = "Conker LR System Link";

    public enum State { Allowed, Missing, Unknown }

    /// <summary>Windows' firewall matters here (not under Wine).</summary>
    public static bool Applies => OperatingSystem.IsWindows() && !Program.OnWine();

    /// <summary>The rule's name for this conker.exe: the prefix and 8 hex digits of its path.</summary>
    public static string RuleName(string exe)
    {
        string full = Path.GetFullPath(exe).ToUpperInvariant();
        byte[] hash = SHA256.HashData(Encoding.UTF8.GetBytes(full));
        return $"{NamePrefix} ({Convert.ToHexString(hash, 0, 4)})";
    }

    /// <summary>Whether this conker.exe has its rule (no admin needed).</summary>
    public static async Task<State> GetStateAsync(string exe)
    {
        if (!Applies)
        {
            return State.Allowed;
        }

        int code = await RunNetshAsync(["advfirewall", "firewall", "show", "rule", $"name={RuleName(exe)}"]);
        return code switch
        {
            0 => State.Allowed,
            1 => State.Missing,
            _ => State.Unknown,
        };
    }

    /// <summary>
    /// Asks Windows once (UAC) and adds the rule: the launcher again, elevated, with
    /// <c>--firewall add</c>. Returns null on success, else why not (the question cancelled).
    /// </summary>
    public static Task<string?> AllowAsync(string exe) => RunElevatedAsync("add", exe);

    /// <summary>Removes this conker.exe's rule (UAC as for adding).</summary>
    public static Task<string?> RemoveAsync(string exe) => RunElevatedAsync("remove", exe);

    private static async Task<string?> RunElevatedAsync(string verb, string exe)
    {
        string? self = Environment.ProcessPath;
        if (self is null)
        {
            return "the launcher's own path is unknown";
        }

        ProcessStartInfo start = new(self)
        {
            UseShellExecute = true,
            Verb = "runas",
            WindowStyle = ProcessWindowStyle.Hidden,
        };
        start.ArgumentList.Add("--firewall");
        start.ArgumentList.Add(verb);
        start.ArgumentList.Add(Path.GetFullPath(exe));
        try
        {
            using Process? p = Process.Start(start);
            if (p is null)
            {
                return T("Windows did not start it");
            }

            await p.WaitForExitAsync();
            return p.ExitCode == 0 ? null : T("Windows' firewall refused it (code {0})", p.ExitCode);
        }
        catch (Win32Exception e) when (e.NativeErrorCode == 1223)
        {
            return T("Windows' question was answered No");
        }
        catch (Win32Exception e)
        {
            return e.Message;
        }
    }

    /// <summary>
    /// <c>conker-launcher.exe --firewall add|remove &lt;exe&gt;</c>, run elevated by
    /// <see cref="AllowAsync"/> (no window). Add: every inbound rule for that program goes first
    /// (block rules from an old Cancel on Windows' own question, an older allow rule), then ours.
    /// Exit code 0 = done.
    /// </summary>
    public static int RunCommand(string[] args)
    {
        if (args.Length < 3 || args[0] != "--firewall")
        {
            return 2;
        }

        string exe = Path.GetFullPath(args[2]);
        string name = RuleName(exe);
        switch (args[1])
        {
            case "add":
                RunNetsh(["advfirewall", "firewall", "delete", "rule", "name=all", "dir=in", $"program={exe}"]);
                return RunNetsh(["advfirewall", "firewall", "add", "rule", $"name={name}", "dir=in", "action=allow",
                    $"program={exe}", "protocol=UDP", $"localport={Ports}", "profile=private,domain", "enable=yes"]);
            case "remove":
                return RunNetsh(["advfirewall", "firewall", "delete", "rule", $"name={name}"]) is 0 or 1 ? 0 : 1;
            case "status":
                return RunNetsh(["advfirewall", "firewall", "show", "rule", $"name={name}"]);
            default:
                return 2;
        }
    }

    private static ProcessStartInfo NetshStart(IEnumerable<string> args)
    {
        ProcessStartInfo start = new(Path.Combine(Environment.SystemDirectory, "netsh.exe"))
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
        };
        foreach (string a in args)
        {
            start.ArgumentList.Add(a);
        }

        return start;
    }

    private static int RunNetsh(IEnumerable<string> args)
    {
        try
        {
            using Process? p = Process.Start(NetshStart(args));
            if (p is null)
            {
                return -1;
            }

            p.StandardOutput.ReadToEnd();
            p.StandardError.ReadToEnd();
            p.WaitForExit();
            return p.ExitCode;
        }
        catch (Win32Exception)
        {
            return -1;
        }
    }

    private static async Task<int> RunNetshAsync(IEnumerable<string> args)
    {
        try
        {
            using Process? p = Process.Start(NetshStart(args));
            if (p is null)
            {
                return -1;
            }

            Task<string> o = p.StandardOutput.ReadToEndAsync();
            Task<string> e = p.StandardError.ReadToEndAsync();
            await Task.WhenAll(o, e);
            await p.WaitForExitAsync();
            return p.ExitCode;
        }
        catch (Win32Exception)
        {
            return -1;
        }
    }
}
