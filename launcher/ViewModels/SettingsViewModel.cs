using System.Collections.ObjectModel;
using System.Globalization;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ConkerLauncher.Services;

namespace ConkerLauncher.ViewModels;

/// <summary>
/// The Settings tab (SPEC 9.3): the F2 menu's entries and tabs (Display, Graphics, Sound, Fixes),
/// built from <c>conker.exe --dump-settings</c>. A change is written to settings.ini shortly after it is made (a moving slider writes once it
/// stops), only the option's own line.
/// </summary>
public sealed partial class SettingsViewModel : ObservableObject, ISettingsOwner
{
    private readonly GameFolder folder;
    private readonly DecensorPatch decensor;
    private readonly Dictionary<string, string> pending = new(StringComparer.OrdinalIgnoreCase);
    private readonly List<SettingItem> items = [];
    private readonly Dictionary<string, string> values = new(StringComparer.OrdinalIgnoreCase);
    private PresetItem? presetRow;
    private bool haveDecensor;

    /// <summary>settings.ini was written before 0.3.4 (no <c>character_foliage_detail</c> line): see Load.</summary>
    private bool before034;
    private readonly DispatcherTimer saveTimer;
    private SettingsSchema? schema;

    /// <summary>The F2 menu as <c>--dump-settings</c> gave it (null until loaded, or when that failed).</summary>
    public SettingsSchema? Schema => schema;

    public SettingsViewModel(GameFolder folder)
    {
        this.folder = folder;
        decensor = new DecensorPatch(folder);
        saveTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(400) };
        saveTimer.Tick += (_, _) => Flush();
        // A language switch (to-do 289): the tab's words and every row's said again (no rebuild:
        // the drop-down that changed the language keeps its place).
        Lang.Changed += (_, _) =>
        {
            OnPropertyChanged(string.Empty);
            foreach (SettingItem item in items)
            {
                item.SayAgain();
            }

            foreach (MenuTab tab in Tabs)
            {
                tab.SayAgain();
            }
        };
    }

    /// <summary>What comes before F2's tabs (nothing today; everything, from a game without tabs).</summary>
    public ObservableCollection<SettingItem> TopItems { get; } = [];

    public ObservableCollection<MenuTab> Tabs { get; } = [];

    /// <summary>The game is running: its F2 menu rewrites settings.ini, so the tab is locked.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsEditable), nameof(SetupWizardEditable))]
    public partial bool IsLocked { get; set; }

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsEditable), nameof(SetupWizardEditable))]
    public partial bool IsLoaded { get; set; }

    public bool IsEditable => IsLoaded && !IsLocked;

    // ---- The Set Up Wizard box (to-do 320, docs/menus-1.0.0.md section 7 answer 5) ----------------
    // settings.ini's first_setup: new (never run; what a new file gets), again (run it at the next
    // start), done. A file without the line was written before the line existed, and the game reads it
    // as again (settings_load in src/settings.c). The box is ticked while the setup will run, ticking
    // writes again, unticking done; while the setup has never run (new, or that older file) it stays
    // ticked and can't be unticked (the user: "can't be toggled off if it hasn't been ran at least
    // once"). The game itself writes done when the setup ends, so the box unticks itself at the next
    // Reload. Shown to everyone since 0.9.0 (was Debug Mode only while the game ran the setup only with
    // --debug; the release switch, user 2026-12-03).

    private bool showingSetup;

    /// <summary>The first-time setup runs at the next start.</summary>
    [ObservableProperty]
    public partial bool SetupWizard { get; set; }

    /// <summary>The setup has never run: the box stays ticked.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(SetupWizardEditable))]
    public partial bool SetupWizardLocked { get; set; }

    public bool SetupWizardEditable => IsEditable && !SetupWizardLocked;

    partial void OnSetupWizardChanged(bool value)
    {
        if (showingSetup || schema is null)
        {
            return;
        }

        if (!value && SetupWizardLocked)
        {
            showingSetup = true;
            SetupWizard = true;
            showingSetup = false;
            return;
        }

        Changed("first_setup", value ? "again" : "done");
    }

    /// <summary>The box as settings.ini says (<paramref name="file"/>; <paramref name="fresh"/>: there is no file yet).</summary>
    private void ShowSetup(Dictionary<string, string> file, bool fresh)
    {
        string state = file.TryGetValue("first_setup", out string? v) ? v.Trim().ToLowerInvariant()
            : fresh ? "new" : "again";
        showingSetup = true;
        SetupWizard = state != "done";
        SetupWizardLocked = state == "new" || (!fresh && !file.ContainsKey("first_setup"));
        showingSetup = false;
    }

    /// <summary>Why the settings can't be shown, or a write that failed.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ErrorText))]
    public partial Said? ErrorSaid { get; set; }

    public string? ErrorText => ErrorSaid?.ToString();

    /// <summary>Reset to defaults was pressed once: it asks before resetting.</summary>
    [ObservableProperty]
    public partial bool ConfirmReset { get; set; }

    /// <summary>Shows the options conker.exe described with the values in settings.ini (error: why it couldn't).</summary>
    public void Load(SettingsSchema? loaded, string? error)
    {
        if (loaded is null)
        {
            ErrorSaid = S("The settings couldn't be read from conker.exe: {0}", error);
            return;
        }

        schema = loaded;
        TopItems.Clear();
        Tabs.Clear();
        items.Clear();
        presetRow = null;
        MenuTab? tab = null;
        foreach (MenuEntry entry in schema.Menu)
        {
            if (entry.Type == "tab")
            {
                tab = new MenuTab(entry.Label);
                Tabs.Add(tab);
                continue;
            }

            SettingItem? item = entry.Type switch
            {
                "section" => new SectionItem(entry),
                "group" => new GroupItem(entry, ApplyGroup),
                "line" => new LineItem(entry),
                "checkbox" => new CheckItem(this, entry),
                "choice" => new ChoiceItem(this, entry),
                "slider" => new SliderItem(this, entry),
                "presets" when schema.Presets.Count > 0 => presetRow = new PresetItem(entry, schema.Presets, ApplyPreset),
                _ => null,
            };
            if (item is not null)
            {
                if (item.Key is { } key && schema.ByKey.TryGetValue(key, out SettingOption? option))
                {
                    item.SetHelp(option.Help);
                }

                if (item.Parent is { } parent && items.FirstOrDefault(i => i.Key == parent) is { } up)
                {
                    item.Depth = up.Depth + 1;
                }

                items.Add(item);
                (tab?.Items ?? TopItems).Add(item);
            }
        }

        IsLoaded = true;
        Reload();
    }

    /// <summary>
    /// A quality-preset option with no line in an existing settings.ini (new since the file was written;
    /// ambient_occlusion in 0.7.0, to-do 52): the value of the one preset all the file's other preset options
    /// match, as the game reads it (preset_fill_new in src/settings.c), so a player on Low or Medium keeps that
    /// preset. No match, or more than one: the default.
    /// </summary>
    private void FillNewPresetOptions(Dictionary<string, string> file)
    {
        if (schema is null || schema.Presets.Count == 0)
        {
            return;
        }

        List<QualityPreset> matches = schema.Presets.Where(p =>
        {
            bool any = false;
            foreach ((string key, string v) in p.Values)
            {
                if (!file.ContainsKey(key) || !values.TryGetValue(key, out string? have))
                {
                    continue;
                }

                any = true;
                if (!string.Equals(have, v, StringComparison.OrdinalIgnoreCase))
                {
                    return false;
                }
            }

            return any;
        }).ToList();
        if (matches.Count != 1)
        {
            return;
        }

        foreach ((string key, string v) in matches[0].Values)
        {
            if (!file.ContainsKey(key) && values.ContainsKey(key))
            {
                values[key] = v;
            }
        }
    }

    /// <summary>Shows what settings.ini holds now (after the game ran, F2 may have changed it).</summary>
    public void Reload()
    {
        if (schema is null)
        {
            return;
        }

        Flush();
        Dictionary<string, string> file;
        try
        {
            file = SettingsFile.Read(SaveFolder.SettingsIni);
        }
        catch (IOException e)
        {
            ErrorSaid = S("settings.ini couldn't be read: {0}", e.Message);
            return;
        }

        haveDecensor = decensor.IsInstalled;
        // No settings.ini yet: what the game would write on this PC (Low on a weak one, to-do 203;
        // Medium on a Steam Deck).
        bool fresh = !File.Exists(SaveFolder.SettingsIni);
        values.Clear();
        foreach (SettingOption option in schema.Options)
        {
            values[option.Key] = file.TryGetValue(option.Key, out string? fv) && schema.Normalize(option, fv) is { } fok
                ? fok
                : fresh ? schema.NewFileValue(option) : option.Default;
        }

        if (!fresh)
        {
            FillNewPresetOptions(file);
        }

        // The Pop-in Fix's switch before 0.3.4 (to-do 219): the game reads 0 as character & foliage detail "original".
        if (values.ContainsKey("character_foliage_detail") && !file.ContainsKey("character_foliage_detail")
            && file.TryGetValue("grass_full_detail", out string? oldPopin) && oldPopin.Trim() == "0")
        {
            values["character_foliage_detail"] = "original";
        }

        // Fast Load on by default from 0.3.4 (to-do 265, once for every player): the game writes every option, so a
        // file without character_foliage_detail (new in 0.3.4) is older, and the game reads its fast_loads as on
        // (settings_load in src/settings.c). Flush writes both lines with the first change, so the file says so.
        before034 = !fresh && values.ContainsKey("character_foliage_detail") && !file.ContainsKey("character_foliage_detail");
        if (before034 && values.ContainsKey("fast_loads"))
        {
            values["fast_loads"] = "1";
        }

        foreach (SettingItem item in items)
        {
            if (item.Key is not { } key || !schema.ByKey.TryGetValue(key, out SettingOption? option))
            {
                continue;
            }

            // A value the game would ignore shows as the default it uses instead.
            string value = values[key];
            item.Show(value);
            if (item is SliderItem { MuteKey: { } muteKey } slider && schema.ByKey.TryGetValue(muteKey, out SettingOption? mute))
            {
                slider.ShowMute(file.TryGetValue(muteKey, out string? m) && schema.Normalize(mute, m) is { } okMute
                    ? okMute
                    : mute.Default);
            }
        }

        ShowChildren();
        ShowSystemLink();
        FollowLanguage();
        ShowSetup(file, fresh);
    }

    /// <summary>
    /// The launcher speaks the Menu language this tab shows (to-do 289): after every reload (F2 may
    /// have changed it) and at once when the player changes it or the Text language, saved or not yet.
    /// </summary>
    private void FollowLanguage() => Lang.Follow(values.GetValueOrDefault("ui_language"), values.GetValueOrDefault("language"));

    /// <summary>
    /// As in F2, a row under a checkbox (the Pop-in Fix's parts, the particle density under one of
    /// them) shows only while that checkbox is on and shown itself; parents come first in the menu.
    /// A row that needs something is greyed out without it: the decensor patch, a checkbox on
    /// (Poo Tint needs Underwater Shimmer, Skip Walk In needs Skip Intro), or a choice at one of the
    /// values the dump lists (Water detail and Ripples need Water Clear or Ultra Clear, HUD Placement
    /// needs HUD Shape 4:3, Shadow softness needs Shadows above original, CRT strength needs CRT on;
    /// to-do 299).
    /// </summary>
    private void ShowChildren()
    {
        foreach (SettingItem item in items)
        {
            item.IsAvailable = item.Needs switch
            {
                null => true,
                "decensor" => haveDecensor,
                string needs when item.NeedsOn is { } on => ChoiceValue(needs) is not { } now
                    || on.Contains(now, StringComparer.OrdinalIgnoreCase),
                string needs => items.OfType<CheckItem>().FirstOrDefault(c => c.Key == needs)?.IsOn ?? true,
            };

            if (item.Parent is { } parent && items.OfType<CheckItem>().FirstOrDefault(c => c.Key == parent) is { } check)
            {
                item.IsShown = check.IsOn && check.IsShown;
            }
            else if (item.Parent is { } chosen && items.OfType<ChoiceItem>().FirstOrDefault(c => c.Key == chosen) is { } choice)
            {
                // ParentValue may list several values with '|' (Update Cutscene: "bat|pan").
                item.IsShown = choice.IsShown && (item.ParentValue is null
                    || item.ParentValue.Split('|').Any(v =>
                        string.Equals(choice.Selected?.Value, v, StringComparison.OrdinalIgnoreCase)));
            }
        }

        foreach (GroupItem group in items.OfType<GroupItem>())
        {
            group.Update(values);
        }

        presetRow?.Update(values);
    }

    // ---- LAN play (System Link, online play MP-3; to-do 66) -------------------------------------
    // Not an F2 entry: settings.ini's system_link (off by default, user 2026-11-22), shown above F2's
    // tabs with the Windows Firewall rule it needs (Services/Firewall.cs).

    private bool showingSystemLink;

    /// <summary>The game described system_link (a build with System Link).</summary>
    [ObservableProperty]
    public partial bool HasSystemLink { get; set; }

    [ObservableProperty]
    public partial bool SystemLinkOn { get; set; }

    /// <summary>Windows' firewall matters here and this conker.exe has no rule yet.</summary>
    [ObservableProperty]
    public partial bool FirewallNeeded { get; set; }

    [ObservableProperty]
    public partial string? FirewallText { get; set; }

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(AllowFirewallCommand))]
    public partial bool FirewallBusy { get; set; }

    private void ShowSystemLink()
    {
        HasSystemLink = schema?.ByKey.ContainsKey("system_link") == true;
        showingSystemLink = true;
        SystemLinkOn = values.TryGetValue("system_link", out string? v) && v != "0";
        showingSystemLink = false;
        _ = CheckFirewallAsync();
    }

    partial void OnSystemLinkOnChanged(bool value)
    {
        if (!showingSystemLink)
        {
            Changed("system_link", value ? "1" : "0");
        }
    }

    private async Task CheckFirewallAsync()
    {
        if (!HasSystemLink || !Firewall.Applies)
        {
            FirewallNeeded = false;
            FirewallText = null;
            return;
        }

        Firewall.State state = await Firewall.GetStateAsync(folder.GameExe);
        FirewallNeeded = state != Firewall.State.Allowed;
        FirewallText = state switch
        {
            Firewall.State.Allowed => T("Windows' firewall lets LAN play through."),
            Firewall.State.Missing => T("LAN play needs Windows' firewall to let the game through (UDP {0}, "
                + "home and work networks). Allow asks Windows once; without it, "
                + "Windows asks when you pick System Link in the game.", Firewall.Ports),
            _ => T("Windows' firewall rules couldn't be read."),
        };
    }

    [RelayCommand(CanExecute = nameof(CanAllowFirewall))]
    private async Task AllowFirewallAsync()
    {
        FirewallBusy = true;
        string? why = await Firewall.AllowAsync(folder.GameExe);
        FirewallBusy = false;
        await CheckFirewallAsync();
        if (why is not null)
        {
            FirewallText = T("Not allowed: {0}. {1}", why, FirewallText);
        }
    }

    private bool CanAllowFirewall() => !FirewallBusy;

    /// <summary>A choice's value now: its row's, else the file's (null: not known).</summary>
    private string? ChoiceValue(string key) =>
        items.OfType<ChoiceItem>().FirstOrDefault(c => string.Equals(c.Key, key, StringComparison.OrdinalIgnoreCase))
            ?.Selected?.Value ?? values.GetValueOrDefault(key);

    /// <summary>A group heading's checkbox (Unload Reloaded): every option it sets, shown and saved shortly.</summary>
    private void ApplyGroup(GroupItem group, bool on)
    {
        foreach ((string key, string onValue, string offValue) in group.Set)
        {
            string value = on ? onValue : offValue;
            foreach (SettingItem item in items.Where(i => string.Equals(i.Key, key, StringComparison.OrdinalIgnoreCase)))
            {
                item.Show(value);
            }

            pending[key] = value;
            values[key] = value;
        }

        saveTimer.Stop();
        saveTimer.Start();
        ShowChildren();
    }

    /// <summary>A quality preset's button: every option it sets, shown and saved shortly.</summary>
    private void ApplyPreset(QualityPreset preset)
    {
        foreach ((string key, string value) in preset.Values)
        {
            foreach (SettingItem item in items.Where(i => string.Equals(i.Key, key, StringComparison.OrdinalIgnoreCase)))
            {
                item.Show(value);
            }

            pending[key] = value;
            values[key] = value;
        }

        saveTimer.Stop();
        saveTimer.Start();
        ShowChildren();
    }

    /// <summary>Writes the changes not saved yet (Play calls this before the game starts).</summary>
    public void Flush()
    {
        saveTimer.Stop();
        if (pending.Count == 0 || schema is null)
        {
            return;
        }

        // A file from before 0.3.4 (see Load): with any change, the two lines that make the game read it as it shows here.
        if (before034)
        {
            foreach (string key in new[] { "character_foliage_detail", "fast_loads" })
            {
                if (values.TryGetValue(key, out string? v))
                {
                    pending.TryAdd(key, v);
                }
            }
        }

        try
        {
            SettingsFile.Write(SaveFolder.SettingsIni, schema, pending);
            before034 = false;
            ErrorSaid = null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            ErrorSaid = S("settings.ini couldn't be saved: {0}", e.Message);
        }

        pending.Clear();
    }

    /// <summary>An item's new value, from the player: saved shortly.</summary>
    public void Changed(string key, string value)
    {
        pending[key] = value;
        values[key] = value;
        saveTimer.Stop();
        saveTimer.Start();
        ShowChildren();
        FollowLanguage();
    }

    [RelayCommand]
    private void AskReset() => ConfirmReset = true;

    [RelayCommand]
    private void CancelReset() => ConfirmReset = false;

    /// <summary>Every option on this tab back to the game's default.</summary>
    [RelayCommand]
    private void Reset()
    {
        ConfirmReset = false;
        if (schema is null)
        {
            return;
        }

        foreach (SettingItem item in items)
        {
            if (item.Key is { } key && schema.ByKey.TryGetValue(key, out SettingOption? option))
            {
                item.Show(option.Default);
                pending[key] = option.Default;
                values[key] = option.Default;
            }

            if (item is SliderItem { MuteKey: { } muteKey } slider && schema.ByKey.TryGetValue(muteKey, out SettingOption? mute))
            {
                slider.ShowMute(mute.Default);
                pending[muteKey] = mute.Default;
            }
        }

        ShowChildren();
        FollowLanguage();
        Flush();
    }
}
