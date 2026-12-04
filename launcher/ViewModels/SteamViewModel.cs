using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ConkerLauncher.Services;

namespace ConkerLauncher.ViewModels;

/// <summary>
/// The Files tab's Steam section (to-do 285, SPEC 9.3): Add to Steam, on real Windows and native
/// Linux (SPEC 9.8; under Wine the release zip's <c>add-to-steam.sh</c> does it).
/// </summary>
public sealed partial class SteamViewModel : ObservableObject
{
    private readonly SteamInstall? steam;
    private readonly SteamBlock blocked;

    public SteamViewModel()
    {
        Available = SteamShortcut.Supported;
        steam = Available ? SteamShortcut.Find() : null;
        blocked = Available ? SteamShortcut.Blocked() : SteamBlock.None;
        // A language switch (to-do 289): every text here said again.
        Lang.Changed += (_, _) => OnPropertyChanged(string.Empty);
    }

    /// <summary>The section shows (real Windows and native Linux; hidden under Wine).</summary>
    public bool Available { get; }

    // Native Linux: Steam can't be closed for this in Game Mode or when it started the launcher (button greyed).
    public string Text => blocked switch
    {
        SteamBlock.GameMode => T("In Game Mode Steam can't close to add the game: switch to Desktop Mode, start the launcher there and click Add to Steam."),
        SteamBlock.StartedBySteam => T("Steam started this launcher, so closing Steam would close it too: start conker-launcher from its folder, then click Add to Steam."),
        _ => steam is null
            ? T("Steam wasn't found on this PC.")
            : T("Adds the launcher to your Steam library as a non-Steam game, with artwork from SteamGridDB. Clicking it again updates it."),
    };

    /// <summary>Steam is open: Yes / No in the button's place first (it closes meanwhile).</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowButton))]
    public partial bool IsAsking { get; set; }

    /// <summary>
    /// Native Linux (the user, 2026-12-01): Steam already has a shortcut to the Windows version (through Proton):
    /// Replace / Keep both / Cancel in the button's place first; a kept one gets " (Proton)" at the end of its name.
    /// </summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowButton), nameof(ProtonQuestion))]
    public partial bool IsAskingProton { get; set; }

    /// <summary>The first shortcut to the Windows version that <see cref="IsAskingProton"/> asks about.</summary>
    private string protonName = "";

    /// <summary>The player's answer for this Add to Steam.</summary>
    private ProtonShortcut proton = ProtonShortcut.None;

    /// <summary>
    /// Native Linux (the user, 2026-12-03, to-do 346): shortcuts to another native copy (the tarball's beside the
    /// AppImage's), asked about in the same place after the Proton question; a kept one gets " (tarball)" or
    /// " (AppImage)" at the end of its name.
    /// </summary>
    private List<SteamShortcut.OtherCopy> copies = [];

    /// <summary>The question in the button's place is the other-copy one (else the Proton one).</summary>
    private bool askingCopy;

    /// <summary>The player's answer about the other copies.</summary>
    private ProtonShortcut copy = ProtonShortcut.None;

    /// <summary>What the shortcut starts: the .AppImage file in the AppImage (its programs move each start).</summary>
    private static string? Target => GameFolder.AppImage ?? Environment.ProcessPath;

    public bool ShowButton => !IsAsking && !IsAskingProton;

    public string ProtonQuestion => askingCopy && copies.Count > 0
        ? T("Steam already has a shortcut to another copy of the native version, \"{0}\" ({1}). Replace it with this one, or keep both? A shortcut kept is then called \"{2}\".",
            copies[0].Name, copies[0].Exe, copies[0].KeptName)
        : T("Steam already has a shortcut to the Windows version (through Proton), \"{0}\". Replace it with this one, or keep both? A shortcut kept is then called \"{1}\".",
            protonName, KeptName);

    /// <summary>The name a kept shortcut gets: " (Proton)" at the end, once (SteamShortcut.Write's rule).</summary>
    private string KeptName => protonName.EndsWith(SteamShortcut.ProtonSuffix, StringComparison.OrdinalIgnoreCase)
        ? protonName : protonName + SteamShortcut.ProtonSuffix;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(AskAddCommand), nameof(AddCommand))]
    public partial bool IsBusy { get; set; }

    /// <summary>What Add to Steam is doing, did, or why it stopped.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Status))]
    public partial Said? StatusSaid { get; set; }

    public string? Status => StatusSaid?.ToString();

    [ObservableProperty]
    public partial bool StatusIsError { get; set; }

    [RelayCommand(CanExecute = nameof(CanAdd))]
    private async Task AskAddAsync()
    {
        proton = ProtonShortcut.None;
        copy = ProtonShortcut.None;
        askingCopy = false;
        copies = steam is not null && Target is { } target ? SteamShortcut.FindOtherCopies(steam, target) : [];
        if (steam is not null && SteamShortcut.FindProton(steam) is { Count: > 0 } found)
        {
            protonName = found[0];
            StatusSaid = null;
            IsAskingProton = true;
            OnPropertyChanged(nameof(ProtonQuestion));
            return;
        }

        await AskCopyOrOnAsync();
    }

    /// <summary>The other-copy question when there is one and it wasn't asked yet, else on to the Steam-is-open one.</summary>
    private async Task AskCopyOrOnAsync()
    {
        if (!askingCopy && copies.Count > 0)
        {
            askingCopy = true;
            StatusSaid = null;
            IsAskingProton = true;
            OnPropertyChanged(nameof(ProtonQuestion));
            return;
        }

        IsAskingProton = false;
        await AskSteamOpenAsync();
    }

    /// <summary>The Steam-is-open question, else straight on.</summary>
    private async Task AskSteamOpenAsync()
    {
        if (SteamShortcut.IsRunning())
        {
            StatusSaid = null;
            IsAsking = true;
            return;
        }

        await AddAsync();
    }

    // Replace / Keep both answer the question shown: the Proton one, then the other-copy one.
    [RelayCommand]
    private Task ReplaceProtonAsync() => AnswerAsync(ProtonShortcut.Replace);

    [RelayCommand]
    private Task KeepProtonAsync() => AnswerAsync(ProtonShortcut.KeepBoth);

    private async Task AnswerAsync(ProtonShortcut answer)
    {
        if (askingCopy)
        {
            copy = answer;
        }
        else
        {
            proton = answer;
        }

        await AskCopyOrOnAsync();
    }

    [RelayCommand]
    private void CancelProton() => IsAskingProton = false;

    [RelayCommand]
    private void CancelAdd() => IsAsking = false;

    [RelayCommand(CanExecute = nameof(CanAdd))]
    private async Task AddAsync()
    {
        IsAsking = false;
        // The AppImage (to-do 346, user 2026-12-03): the shortcut starts the .AppImage file, not the program inside it
        // (that one is at a new place each start).
        if (steam is null || Target is not { } launcher)
        {
            return;
        }

        IsBusy = true;
        StatusIsError = false;
        // Progress lines arrive later than the result can: none after it.
        bool done = false;
        try
        {
            SteamResult r = await SteamShortcut.AddAsync(steam, launcher, new Progress<Said>(text =>
            {
                if (!done)
                {
                    StatusSaid = text;
                }
            }), proton, copy);
            done = true;
            Said pictures = r.Pictures == r.PicturesWanted
                ? S("with its artwork")
                : r.Pictures == 0 ? S("without artwork (SteamGridDB couldn't be reached)")
                : S("with {0} of {1} pictures (SteamGridDB couldn't send the rest)", r.Pictures, r.PicturesWanted);
            Said? protonSaid = r.ProtonShortcuts == 0 ? null
                : proton == ProtonShortcut.Replace ? S("The shortcut to the Windows version was taken out.")
                : S("The shortcut to the Windows version is now named \"{0}\".", KeptName);
            Said? copySaid = r.OtherCopies == 0 || copies.Count == 0 ? null
                : copy == ProtonShortcut.Replace ? S("The shortcut to the other copy was taken out.")
                : S("The shortcut to the other copy is now named \"{0}\".", copies[0].KeptName);
            StatusSaid = (r.Updated
                ? S("Updated in Steam for {0}, {1}. Steam is starting.", r.Account, pictures)
                : S("Added to Steam for {0}, {1}. Steam is starting.", r.Account, pictures)).Then(protonSaid).Then(copySaid);
        }
        catch (SteamException e)
        {
            done = true;
            StatusSaid = e.Text;
            StatusIsError = true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            done = true;
            StatusSaid = S("Adding it to Steam failed: {0}", Why(e));
            StatusIsError = true;
        }
        finally
        {
            IsBusy = false;
        }
    }

    private bool CanAdd() => steam is not null && blocked == SteamBlock.None && !IsBusy;
}
