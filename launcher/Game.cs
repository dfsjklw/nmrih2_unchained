using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace Unchained;

/// <summary>the steam install is only ever read</summary>
static class Game
{
    const uint PeTimestamp = 0xbd057602;  // build 27282489, as in sdk\game.h
    const string Exe = "NMRiH2-Win64-Shipping.exe";
    const string Binaries = @"NMRiH2\Binaries\Win64";

    /// <summary>big and read-only, so linked</summary>
    static readonly string[] Linked = ["Engine", @"NMRiH2\Content", @"NMRiH2\Plugins"];

    public static readonly string Home = Path.GetDirectoryName(Environment.ProcessPath)!;
    public static readonly string Files = Path.Combine(Home, "files");
    public static readonly string Dir = Path.Combine(Home, "game");
    static readonly string Bin = Path.Combine(Dir, Binaries);
    public static readonly string Root = Path.Combine(Dir, "Unchained");
    public static readonly string Mods = Path.Combine(Root, "mods");
    public static readonly string Config = Path.Combine(Root, "unchained.ini");

    static bool IsStock(string dir) => File.Exists(Path.Combine(dir, Binaries, Exe)) && !Same(dir, Dir);

    static bool Same(string a, string b) =>
        string.Equals(Path.GetFullPath(a).TrimEnd('\\'), Path.GetFullPath(b).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);

    public static string? FindStock()
    {
        var saved = Ini.Get(Config, "Launcher", "Stock");
        if (saved != "" && IsStock(saved)) return saved;
        if (Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) is not string steam) return null;

        var libraries = new List<string> { steam };
        var list = Path.Combine(steam, @"steamapps\libraryfolders.vdf");
        if (File.Exists(list))
            foreach (Match m in Regex.Matches(File.ReadAllText(list), "\"path\"\\s+\"([^\"]+)\""))
                libraries.Add(m.Groups[1].Value.Replace(@"\\", @"\"));
        return libraries.Select(l => Path.GetFullPath(Path.Combine(l, @"steamapps\common\nmrih2"))).FirstOrDefault(IsStock);
    }

    public static void SetStock(string dir)
    {
        if (!IsStock(dir)) throw new IOException(Lang.T("That folder does not contain No More Room in Hell 2."));
        Directory.CreateDirectory(Root);
        Ini.Set(Config, "Launcher", "Stock", dir);
    }

    /// <summary>core moves a new one into the game's options at the next start, and those have the say after that</summary>
    public static string Language
    {
        get => new[]
        {
            Ini.Get(Config, "Launcher", "Language"),
            Ini.Get(Path.Combine(Dir, @"UserData\Saved\Config\Windows\GameUserSettings.ini"), "Internationalization", "Language"),
            CultureInfo.CurrentUICulture.Name,
        }.First(l => l != "");
        set
        {
            Directory.CreateDirectory(Root);
            Ini.Set(Config, "Launcher", "Language", value);
        }
    }

    static IEnumerable<Process> Ours()
    {
        foreach (var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Exe)))
            using (p)
            {
                var ours = false;
                try { ours = Same(p.MainModule!.FileName, Path.Combine(Bin, Exe)); }
                catch { /* it has exited, or windows won't let us look */ }
                if (ours) yield return p;
            }
    }

    public static bool Running() => Ours().Any();

    public static async Task Closed()
    {
        foreach (var p in Ours()) await p.WaitForExitAsync();
    }

    public static bool Supported(string? dir = null)
    {
        var file = Path.Combine(dir ?? Dir, Binaries, Exe);
        if (!File.Exists(file)) return false;
        using var exe = new BinaryReader(File.OpenRead(file));
        try
        {
            exe.BaseStream.Position = 0x3c;
            exe.BaseStream.Position = exe.ReadUInt32() + 8L;
            return exe.ReadUInt32() == PeTimestamp;
        }
        catch (EndOfStreamException) { return false; }  // steam is mid-chew
    }

    // never eats a build we don't know. learned that one the hard way
    public static void Setup(string stock)
    {
        Directory.CreateDirectory(Bin);
        Directory.CreateDirectory(Mods);
        foreach (var l in Linked) Link(Path.Combine(Dir, l), Path.Combine(stock, l));
        if (!Running() && Supported(stock)) CopyBinaries(Path.Combine(stock, Binaries));

        Install(Path.Combine(Files, @"core\dsound.dll"), Path.Combine(Bin, "dsound.dll"));
        Install(Path.Combine(Files, @"core\tables.json"), Path.Combine(Root, @"progress\tables.json"));
        Install(Path.Combine(Files, @"core\scripting.html"), Path.Combine(Root, "scripting.html"));
        foreach (var file in Directory.GetFiles(Path.Combine(Files, @"core\lang")))
            Install(file, Path.Combine(Root, "lang", Path.GetFileName(file)));
        var maps = Path.Combine(Root, "maps.txt");
        if (!File.Exists(maps)) Install(Path.Combine(Files, @"core\maps.txt"), maps);  // the player's to edit
        foreach (var mod in Directory.GetDirectories(Path.Combine(Files, "mods"))) InstallMod(mod);

        CopyGraphicsSettings();
    }

    static void CopyBinaries(string from)
    {
        foreach (var file in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories))
        {
            // skips the dsound.dll of another mod and what disassemblers leave behind
            if (Regex.IsMatch(Path.GetFileName(file), @"\.(id[0-9b]|nam|til|i64)$|^dsound\.dll$", RegexOptions.IgnoreCase)) continue;
            var to = Path.Combine(Bin, Path.GetRelativePath(from, file));
            var (theirs, ours) = (new FileInfo(file), new FileInfo(to));
            if (ours.Exists && theirs.Length == ours.Length && theirs.LastWriteTimeUtc == ours.LastWriteTimeUtc) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(to)!);
            File.Copy(file, to, true);
        }
    }

    static void InstallMod(string from)
    {
        var id = Path.GetFileName(from);
        var to = Path.Combine(Mods, id);
        foreach (var file in Directory.GetFiles(from, "*", SearchOption.AllDirectories))
            Install(file, Path.Combine(to, Path.GetRelativePath(from, file)));

        // every script in these folders runs, so the ones we dropped have to go
        foreach (var part in new[] { "client", "server", "shared" })
            if (Directory.Exists(Path.Combine(to, part)))
                foreach (var file in Directory.GetFiles(Path.Combine(to, part), "*.luau"))
                    if (!File.Exists(Path.Combine(from, part, Path.GetFileName(file)))) File.Delete(file);

        if (Ini.Get(Config, "Mods", id) == "") Ini.Set(Config, "Mods", id, "0");  // off at first, mods are a choice
    }

    static void CopyGraphicsSettings()
    {
        const string settings = @"Saved\Config\Windows";
        var to = Path.Combine(Dir, "UserData", settings);
        var from = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NMRiH2", settings, "GameUserSettings.ini");
        if (Directory.Exists(to) || !File.Exists(from)) return;
        Directory.CreateDirectory(to);
        File.Copy(from, Path.Combine(to, "GameUserSettings.ini"));
    }

    /// <summary>windows won't overwrite a loaded dll but lets us rename it, so this works while the game is open</summary>
    static void Install(string from, string to)
    {
        var folder = Path.GetDirectoryName(to)!;
        Directory.CreateDirectory(folder);
        foreach (var old in Directory.GetFiles(folder, Path.GetFileName(to) + ".*.old"))
            try { File.Delete(old); }
            catch { /* still in use */ }
        if (File.Exists(to))
        {
            if (File.ReadAllBytes(from).AsSpan().SequenceEqual(File.ReadAllBytes(to))) return;
            File.Move(to, $"{to}.{DateTime.Now:yyyyMMddHHmmssfff}.old");
        }
        File.Copy(from, to);
    }

    static void Link(string link, string target)
    {
        var d = new DirectoryInfo(link);
        if (d.Exists)
        {
            if (!d.Attributes.HasFlag(FileAttributes.ReparsePoint))
                throw new IOException($"{link} is a real folder. Move it away, so setup can put a link to the Steam install there.");
            if (d.LinkTarget is { } t && Same(t, target)) return;
            d.Delete();  // removes the link only
        }
        // as variables with late expansion, so cmd leaves a % or & in a folder's name alone
        var mklink = new ProcessStartInfo("cmd.exe", "/d /v:on /c mklink /J \"!UNCHAINED_LINK!\" \"!UNCHAINED_TARGET!\"") { CreateNoWindow = true, UseShellExecute = false };
        mklink.Environment["UNCHAINED_LINK"] = link;
        mklink.Environment["UNCHAINED_TARGET"] = target;
        using var p = Process.Start(mklink)!;
        p.WaitForExit();
        if (p.ExitCode != 0) throw new IOException($"Could not link {target}");
    }

    public static void Play(bool noMods, bool server = false)
    {
        var s = new ProcessStartInfo(Path.Combine(Bin, Exe)) { WorkingDirectory = Bin, UseShellExecute = false };
        // no easy anti-cheat, no splash picture
        s.Arguments = $"-NoEAC -NOSPLASH -UserDir=\"{Dir.Replace('\\', '/')}/UserData/\"";
        if (server) s.Arguments += " -UnchainedServer -nullrhi -nosound -unattended";
        // what steam sets itself. without them the game asks steam to start the normal install
        s.Environment["SteamAppId"] = s.Environment["SteamGameId"] = "292000";
        if (noMods) s.Environment["UNCHAINED_NO_MODS"] = "1";
        Process.Start(s)?.Dispose();
    }
}
