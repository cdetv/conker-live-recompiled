using System.Diagnostics;

namespace ConkerLauncher.Services;

/// <summary>
/// Native Linux (N3.14, session 13; the user, 2026-12-01: "Yes, add it"): whether the game's GPU renderer can run
/// here, from <c>conker --gpu-check</c> (src/gpu_check.c: Vulkan asked directly, DXVK 3.1's needs). Null when it
/// can, on Windows, or when the check itself didn't run (the game then says so itself if its renderer fails);
/// else the line to show above Play.
/// </summary>
public static class GpuCheck
{
    public static async Task<Said?> RunAsync(GameFolder folder)
    {
        if (!OperatingSystem.IsLinux() || !File.Exists(folder.GameExe))
        {
            return null;
        }

        var start = new ProcessStartInfo(folder.GameExe, "--gpu-check")
        {
            WorkingDirectory = folder.Root,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = System.Text.Encoding.UTF8,
        };
        string output;
        try
        {
            using Process? process = OwnProcesses.Start(start);
            if (process is null)
            {
                return null;
            }

            try
            {
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(20));
                Task<string> o = process.StandardOutput.ReadToEndAsync(timeout.Token);
                Task<string> e = process.StandardError.ReadToEndAsync(timeout.Token);
                await process.WaitForExitAsync(timeout.Token);
                output = await o;
                await e;
            }
            finally
            {
                OwnProcesses.Forget(process);
            }
        }
        catch (Exception e) when (e is IOException or System.ComponentModel.Win32Exception or OperationCanceledException
                                       or InvalidOperationException)
        {
            return null;
        }

        string line = output.Split('\n', 2)[0].Trim();
        string[] parts = line.Split(' ', 2);
        string what = parts.Length > 1 ? parts[1] : "";
        return parts[0] switch
        {
            "too-old" => S("Your graphics driver is too old for this version of the game ({0}): it would draw on the processor, far too slowly to play. Update the driver (Mesa 24.3 or newer for AMD, Mesa 25.1 for Intel, NVIDIA 575 or newer), or play the Windows version through Proton.", what),
            "no-vulkan" => S("No Vulkan graphics driver was found: the game would draw on the processor, far too slowly to play. Install your graphics card's Vulkan driver (Mesa's, or NVIDIA's own), or play the Windows version through Proton."),
            "no-device" or "cpu-only" => S("Vulkan found no graphics card: the game would draw on the processor, far too slowly to play. Check that your graphics card's Vulkan driver is installed, or play the Windows version through Proton."),
            _ => null,
        };
    }
}
