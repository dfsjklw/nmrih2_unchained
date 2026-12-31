using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Navigation;

namespace Unchained;

record Note(string Version, string Page, string Author, string Profile, string[] Lines);

partial class MainWindow : Window
{
    readonly Updater updater;
    readonly bool source = Directory.Exists(Path.Combine(Game.Home, ".git"));  // or an update would eat somebody's build
    CancellationTokenSource stop = new();
    Release? target;
    Action? retry;
    bool busy, installing;
    readonly Stopwatch clock = new();
    long counted;
    string speed = "";

    /// <summary>the launcher was replaced, so the new one takes over</summary>
    public bool Restart { get; private set; }

    public MainWindow(Updater updater)
    {
        this.updater = updater;
        InitializeComponent();
        FontFamily = new(new Uri("pack://application:,,,/"), "./art/#Chivo Mono, Consolas");
        Languages.ItemsSource = Lang.All.Select(l => l.Name);
        Languages.SelectedIndex = Lang.Current;
        Languages.SelectionChanged += (_, _) =>
        {
            Game.Language = Lang.All[Languages.SelectedIndex].Code;
            Lang.Use(Game.Language);
            Check();
        };
        Loaded += (_, _) => Check();
    }

    /// <param name="done">0 to 1. the button fills up with it</param>
    void Show(string main, bool ready, string? second = null, double done = 0, string detail = "")
    {
        Main.Content = main;
        AutomationProperties.SetHelpText(Main, detail);
        Main.IsEnabled = Languages.IsEnabled = ready;
        Main.Tag = ready ? 1.0 : done;
        Second.Content = second;
        Second.Visibility = second == null ? Visibility.Hidden : Visibility.Visible;
    }

    void Fail(string what, Action again)
    {
        ErrorText.Text = what;
        Retry.Content = Lang.T("RETRY");
        retry = again;
        Error.Visibility = Visibility.Visible;
    }

    async void Check()
    {
        var mine = stop.Token;
        Error.Visibility = Visibility.Collapsed;
        Show(Lang.T("CHECKING"), false, Lang.T("PLAY WITHOUT UPDATING"));
        try
        {
            var releases = await updater.Releases(mine);
            Notes.ItemsSource = releases.Select(Read).Where(n => n.Lines.Length > 0).Take(15).ToList();
            Scroll.ScrollToTop();
            Scroll.Visibility = Visibility.Visible;
            if (!source) target = await Task.Run(() => updater.Find(releases), mine);
        }
        catch (Exception) when (mine.IsCancellationRequested) { return; }
        catch (Exception x) { Fail(x.Message, Check); }
        await Idle();
    }

    async Task Idle()
    {
        var here = Manifest.Number(updater.Installed()?.Version);
        Here.Text = source ? "Built from source, updates are off" : here == null ? Lang.T("Unknown version installed") : Lang.T("* installed", here);
        There.Text = target == null || target.Version == here ? "" : Lang.T("* available", target.Version);
        if (Game.Running())
        {
            Show(Lang.T("RUNNING"), false);
            await Game.Closed();
        }
        if (target == null) Show(Lang.T("PLAY"), true);
        else Show(target.Version == here ? Lang.T("REPAIR") : Lang.T("UPDATE"), true, Lang.T("PLAY WITHOUT UPDATING"));
    }

    async void Update()
    {
        Error.Visibility = Visibility.Collapsed;
        busy = true;
        clock.Reset();
        speed = "";
        Show(Lang.T("DOWNLOADING"), false, Lang.T("CANCEL"));
        try
        {
            Restart = await updater.Install(target!, Progress, async () =>
            {
                if (Game.Running()) Show(Lang.T("CLOSE THE GAME"), false, Lang.T("CANCEL"), 1);
                await Game.Closed().WaitAsync(stop.Token);
                installing = true;
                Show(Lang.T("INSTALLING"), false, null, 1);
            }, stop.Token);
            target = null;
        }
        catch (OperationCanceledException) { stop = new(); }
        catch (Exception x) { Fail(x.Message + " " + Lang.T("Nothing was changed."), Update); }
        installing = false;
        busy = false;
        if (Restart) Close();
        else await Idle();
    }

    void Progress(long done, long total)
    {
        if (!clock.IsRunning || clock.ElapsedMilliseconds >= 1000)
        {
            if (clock.IsRunning)
            {
                var rate = (done - counted) / clock.Elapsed.TotalSeconds;
                speed = rate < 1e6 ? $", {rate / 1e3:0} KB/s" : $", {rate / 1e6:0.0} MB/s";
            }
            counted = done;
            clock.Restart();
        }
        Show(Lang.T("DOWNLOADING *%", 100 * done / total), false, Lang.T("CANCEL"), (double)done / total, Lang.T("* of * MB", $"{done / 1e6:0.0}", $"{total / 1e6:0.0}") + speed);
    }

    async void Play()
    {
        stop.Cancel();
        Error.Visibility = Visibility.Collapsed;
        busy = true;
        Show(Lang.T("STARTING"), false, null, 1);
        try
        {
            if (await Program.Start(false, false))
            {
                Close();
                return;
            }
        }
        catch (Exception x) { Fail(x.Message, Play); }
        busy = false;
        stop = new();
        await Idle();
    }

    static Note Read(Release r) => new(r.Version.ToString(), r.Page, r.Author, "https://github.com/" + Uri.EscapeDataString(r.Author), [.. r.Notes.Split('\n').Select(l => l.Trim())
        .Where(l => l.StartsWith("- ") || l.StartsWith("* ")).Select(l => Regex.Replace(l[2..], @"\*\*|`|\[([^\]]*)\]\([^)]*\)", "$1"))]);

    void OnMain(object sender, RoutedEventArgs e)
    {
        if (target == null) Play();
        else Update();
    }

    void OnSecond(object sender, RoutedEventArgs e)
    {
        if (busy) stop.Cancel();
        else Play();
    }

    void OnRetry(object sender, RoutedEventArgs e) => retry!();

    void OnLink(object sender, RequestNavigateEventArgs e) =>
        Process.Start(new ProcessStartInfo(e.Uri.AbsoluteUri) { UseShellExecute = true })?.Dispose();

    void OnMinimize(object sender, RoutedEventArgs e) => WindowState = WindowState.Minimized;

    void OnClose(object sender, RoutedEventArgs e) => Close();

    protected override void OnClosing(CancelEventArgs e)
    {
        e.Cancel = installing;  // takes a moment, and half an update is no update
        if (!installing) stop.Cancel();
        base.OnClosing(e);
    }
}
