using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using Microsoft.Win32;

namespace Unchained;

/// <summary>opens the launcher. --play, --no-mods and --server start right away and only show something when they can't</summary>
static class Program
{
    const string Title = "NMRiH2: Unchained";
    static string Unsupported => Lang.T("Unchained does not support this version of the game. Update both.");

    [STAThread]
    static int Main(string[] args)
    {
        Lang.Use(Game.Language);
        using var once = new Mutex(false, "NMRiH2-Unchained");
        // after an update the old one is still on its way out
        if (!Take(once, args.Contains("--updated") ? Timeout.Infinite : 0))
        {
            if (args.Contains("--server") || args.Contains("--setup")) return Refuse("The launcher is open. Close it, then try again.");
            SetForegroundWindow(FindWindowW(null, Title));
            return 0;
        }
        var restart = false;
        try
        {
            var updater = new Updater(Game.Home);
            restart = updater.Recover();
            if (restart) return 0;
            if (args.Contains("--setup")) return SetupOnly();
            var (server, bare) = (args.Contains("--server"), args.Contains("--no-mods"));
            if (server || bare || args.Contains("--play"))
                return Start(bare, server).GetAwaiter().GetResult() ? 0 : 1;
            var window = new MainWindow(updater);
            new Application().Run(window);
            restart = window.Restart;
            args = ["--updated"];
            return 0;
        }
        catch (Exception x) { return Refuse(x.Message); }
        finally
        {
            once.ReleaseMutex();
            if (restart) Process.Start(Environment.ProcessPath!, args)?.Dispose();
        }
    }

    static bool Take(Mutex once, int wait)
    {
        try { return once.WaitOne(wait); }
        catch (AbandonedMutexException) { return true; }  // the last one crashed
    }

    static int Refuse(string why)
    {
        MessageBox.Show(why, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        return 1;
    }

    /// <returns>false when the player changed their mind</returns>
    public static async Task<bool> Start(bool noMods, bool server)
    {
        if (Game.Running()) throw new InvalidOperationException(Lang.T("Unchained is already running."));
        var stock = Game.FindStock() ?? Choose();
        if (stock == null) return false;
        await Task.Run(() => Game.Setup(stock));
        // no guard = straight to the official servers with no eac. absolutely not
        if (!Game.Supported()) throw new InvalidOperationException(Unsupported);
        if (!Game.Supported(stock))  // old exe, new data, good luck
        {
            if (server) throw new InvalidOperationException("The game was updated. Update Unchained to host.");
            if (!Ask(Lang.T("The game was updated and Unchained may crash until it is too. Play anyway?"))) return false;
        }
        if (!await Task.Run(StartSteam)) throw new InvalidOperationException(Lang.T("Sign in to Steam, then try again."));
        Game.Play(noMods, server);
        return true;
    }

    /// <summary>prepares the copy without starting it. the result goes to setup.log</summary>
    static int SetupOnly()
    {
        var log = Path.Combine(Game.Home, "setup.log");
        try
        {
            Game.Setup(Game.FindStock() ?? throw new IOException("Game not found"));
            if (!Game.Supported()) throw new InvalidOperationException(Unsupported);
            File.WriteAllText(log, "ok");
            return 0;
        }
        catch (Exception x)
        {
            File.WriteAllText(log, x.ToString());
            return 1;
        }
    }

    static bool Ask(string question) =>
        MessageBox.Show(question, Title, MessageBoxButton.YesNo, MessageBoxImage.Warning) == MessageBoxResult.Yes;

    static string? Choose()
    {
        var d = new OpenFolderDialog { Title = Lang.T("Choose the No More Room in Hell 2 folder") };
        if (d.ShowDialog() != true) return null;
        Game.SetStock(d.FolderName);
        return d.FolderName;
    }

    [DllImport("user32", CharSet = CharSet.Unicode)]
    static extern nint FindWindowW(string? type, string title);

    [DllImport("user32")]
    static extern bool SetForegroundWindow(nint window);

    const string SteamKey = @"HKEY_CURRENT_USER\Software\Valve\Steam";

    static bool SteamReady() =>
        Process.GetProcessesByName("steam").Length > 0 && Registry.GetValue(SteamKey + @"\ActiveProcess", "ActiveUser", 0) is int and not 0;

    static bool StartSteam()
    {
        if (SteamReady()) return true;
        if (Registry.GetValue(SteamKey, "SteamExe", null) is not string exe || !File.Exists(exe)) return false;
        Process.Start(new ProcessStartInfo(exe, "-silent") { UseShellExecute = false })?.Dispose();
        for (var i = 0; i < 90; i++)
        {
            Thread.Sleep(1000);
            if (!SteamReady()) continue;
            Thread.Sleep(3000);  // signed in, but its services need a moment
            return true;
        }
        return false;
    }
}
