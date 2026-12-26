using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ConkerLauncher.Services;

namespace ConkerLauncher.ViewModels;

/// <summary>A copy in the Files tab's list: the save's folder name and the copy's time.</summary>
public sealed class SaveBackupItem(SaveBackup backup)
{
    public SaveBackup Backup { get; } = backup;

    // A story save's folder is GameN: shown "Game N" (Menu Layout's saves too); other saves by their folder's name.
    public string Name => Backup.Save.StartsWith("Game", StringComparison.Ordinal) && Backup.Save.Length > 4
                          && Backup.Save[4..].All(char.IsAsciiDigit)
        ? T("Game {0}", Backup.Save[4..]) : Backup.Save;

    public string Text => $"{Name}: {Lang.Date(Backup.Time)}";
}

/// <summary>
/// Automatic save backups in the Files tab (to-do 487, SPEC 9.3): the game keeps each save's last five copies by
/// itself; Restore puts one back after asking, with the game closed.
/// </summary>
public sealed partial class SaveBackupsViewModel : ObservableObject
{
    private readonly Func<bool> gameRunning;

    public SaveBackupsViewModel(Func<bool> gameRunning)
    {
        this.gameRunning = gameRunning;
        Refresh();
        // A language switch (to-do 289): every text here said again (the list's dates too).
        Lang.Changed += (_, _) =>
        {
            Refresh();
            OnPropertyChanged(string.Empty);
        };
    }

    public ObservableCollection<SaveBackupItem> Items { get; } = [];

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(RestoreQuestion))]
    [NotifyCanExecuteChangedFor(nameof(AskRestoreCommand))]
    public partial SaveBackupItem? Selected { get; set; }

    public bool HasItems => Items.Count > 0;

    public string? EmptyText => HasItems ? null : T("None yet: the game makes them as you play.");

    [ObservableProperty]
    public partial bool ConfirmRestore { get; set; }

    public string RestoreQuestion => Selected is not { } s ? ""
        : T("Put \"{0}\" back as it was on {1}? The save as it is now is copied to the backups folder first.",
            s.Name, Lang.Date(s.Backup.Time));

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(StatusText))]
    public partial Said? StatusSaid { get; set; }

    public string? StatusText => StatusSaid?.ToString();

    [ObservableProperty]
    public partial bool StatusIsError { get; set; }

    /// <summary>Looks at backups\auto again (the window's activation, the game's end, a language switch).</summary>
    public void Refresh()
    {
        string? keep = Selected?.Backup.Dir;
        List<SaveBackup> list;
        try
        {
            list = SaveBackups.List(SaveFolder.Root);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            list = [];
        }

        Items.Clear();
        foreach (SaveBackup b in list)
        {
            Items.Add(new SaveBackupItem(b));
        }

        Selected = Items.FirstOrDefault(i => i.Backup.Dir == keep) ?? Items.FirstOrDefault();
        OnPropertyChanged(nameof(HasItems));
        OnPropertyChanged(nameof(EmptyText));
    }

    private bool CanAskRestore() => Selected is not null;

    [RelayCommand(CanExecute = nameof(CanAskRestore))]
    private void AskRestore()
    {
        StatusSaid = null;
        if (gameRunning())
        {
            StatusSaid = S("Close the game first: it is using the user files.");
            StatusIsError = true;
            return;
        }

        ConfirmRestore = true;
    }

    [RelayCommand]
    private void CancelRestore() => ConfirmRestore = false;

    [RelayCommand]
    private async Task Restore()
    {
        ConfirmRestore = false;
        if (Selected is not { } item)
        {
            return;
        }

        if (gameRunning())
        {
            StatusSaid = S("Close the game first: it is using the user files.");
            StatusIsError = true;
            return;
        }

        try
        {
            await Task.Run(() => SaveBackups.Restore(SaveFolder.Root, item.Backup));
            StatusSaid = S("\"{0}\" is back as it was on {1}.", item.Name, Lang.Date(item.Backup.Time));
            StatusIsError = false;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            StatusSaid = S("The copy couldn't be put back: {0}", Lang.Why(e));
            StatusIsError = true;
        }

        Refresh();
    }
}
