using System.Diagnostics;
using System.IO;
using System.Windows.Forms;
using Microsoft.Win32;

namespace Unchained;

/// <summary>Starts the game, or a server with --server, and nothing else. Shows something only when it cannot.</summary>
static class Program
{
    const string Title = "NMRiH2: Unchained";
    const string Unsupported = "Unchained does not support this version of the game. Update both.";

    [STAThread]
    static int Main(string[] args)
    {
        if (args.Contains("--setup")) return SetupOnly();
        var server = args.Contains("--server");
        using var once = new Mutex(true, "NMRiH2-Unchained", out var first);
        if (!first) return 0;  // the other one starts it
        if (Game.Running())
        {
            MessageBox.Show("Unchained is already running.", Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
            return 1;
        }
        try
        {
            var stock = Game.FindStock() ?? Choose();
            if (stock == null) return 1;
            Game.Setup(stock);
            // no guard = straight to the official servers with no eac. absolutely not
            if (!Game.Supported()) throw new InvalidOperationException(Unsupported);
            if (!Game.Supported(stock))  // old exe, new data, good luck
            {
                if (server) throw new InvalidOperationException("The game was updated. Update Unchained to host.");
                if (!Ask("The game was updated and Unchained may crash until it is too. Play anyway?")) return 1;
            }
            if (!StartSteam()) throw new InvalidOperationException("Sign in to Steam, then try again.");
            Game.Play(args.Contains("--no-mods"), server);
            return 0;
        }
        catch (Exception x)
        {
            MessageBox.Show(x.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return 1;
        }
    }

    /// <summary>Prepares the copy without starting it. The result goes to setup.log.</summary>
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
        MessageBox.Show(question, Title, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) == DialogResult.Yes;

    static string? Choose()
    {
        using var d = new FolderBrowserDialog { Description = "Choose the No More Room in Hell 2 folder", UseDescriptionForTitle = true };
        if (d.ShowDialog() != DialogResult.OK) return null;
        Game.SetStock(d.SelectedPath);
        return d.SelectedPath;
    }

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
