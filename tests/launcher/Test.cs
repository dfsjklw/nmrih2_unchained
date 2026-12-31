// a fake steam install, in the folder that holds this copy of the exe. the real one stays out of reach
using System.IO;
using Unchained;

var fail = 0;
void Check(bool ok, string what)
{
    Console.WriteLine((ok ? "ok   " : "FAIL ") + what);
    if (!ok) fail++;
}

if (!File.Exists(Path.Combine(Game.Home, "TESTROOT")))
{
    Console.WriteLine("FAIL not in a test folder");
    return 1;
}

var stock = Path.Combine(Game.Home, "stock");
var bin = Path.Combine(stock, @"NMRiH2\Binaries\Win64");
foreach (var d in new[] { "Engine", @"NMRiH2\Content", @"NMRiH2\Plugins", @"NMRiH2\Binaries\Win64\sub" })
    Directory.CreateDirectory(Path.Combine(stock, d));
var exe = new byte[0x200];
BitConverter.GetBytes(0x80).CopyTo(exe, 0x3c);
BitConverter.GetBytes(0xbd057602u).CopyTo(exe, 0x88);
File.WriteAllBytes(Path.Combine(bin, "NMRiH2-Win64-Shipping.exe"), exe);
File.WriteAllText(Path.Combine(bin, @"sub\a.dll"), "a");
File.WriteAllText(Path.Combine(bin, "x.i64"), "db");
File.WriteAllText(Path.Combine(stock, @"Engine\keep.txt"), "keep");
string[] Snapshot() => Directory.GetFiles(stock, "*", SearchOption.AllDirectories)
    .Select(f => f + File.GetLastWriteTimeUtc(f).Ticks + File.ReadAllText(f)).Order().ToArray();
var before = Snapshot();

var refused = false;
try { Game.SetStock(Game.Home); }
catch (IOException) { refused = true; }
Check(refused, "a folder without the game is refused");
Game.SetStock(stock);
Check(Game.FindStock() == stock, "chosen folder is remembered");

Game.Setup(stock);
Game.Setup(stock);
var copy = Path.Combine(Game.Dir, @"NMRiH2\Binaries\Win64");
Check(File.Exists(Path.Combine(copy, @"sub\a.dll")) && File.Exists(Path.Combine(copy, "dsound.dll")) &&
      !File.Exists(Path.Combine(copy, "x.i64")), "binaries and core are copied");
Check(File.Exists(Path.Combine(Game.Dir, @"Engine\keep.txt")), "game data is linked");
Check(Game.Supported(), "known game version is recognised");
Check(Directory.GetFiles(Game.Dir, "*.old", SearchOption.AllDirectories).Length == 0, "second setup changes nothing");
Check(File.Exists(Path.Combine(Game.Mods, @"progression\mod.dll")), "core mods have their code");
Check(File.Exists(Path.Combine(Game.Root, @"progress\tables.json")), "the tables for progress are there");

var ids = Directory.GetDirectories(Game.Mods).Select(d => Path.GetFileName(d)!).ToArray();
var bundled = Directory.GetDirectories(Path.Combine(Game.Home, @"files\mods")).Length;
Check(ids.Length == bundled && ids.All(i => Ini.Get(Game.Config, "Mods", i) == "0"), "built-in mods are off after setup");

// an update over a copy that somebody has played with
void Put(string at, string text)
{
    var f = Path.Combine(Game.Mods, at);
    Directory.CreateDirectory(Path.GetDirectoryName(f)!);
    File.WriteAllText(f, text);
}
bool Has(string at) => File.Exists(Path.Combine(Game.Mods, at));
var maps = Path.Combine(Game.Root, "maps.txt");
File.WriteAllText(maps, "mine");
Ini.Set(Game.Config, "Mods", "progression", "1");
var ours = Path.Combine(Game.Home, @"files\mods\progression\server");
Directory.CreateDirectory(ours);
File.WriteAllText(Path.Combine(ours, "kept.luau"), "newer");
Put(@"progression\server\gone.luau", "x");
Put(@"progression\server\kept.luau", "older");
Put(@"progression\config.ini", "x");
Put(@"once-bundled\server\a.luau", "x");
Put(@"source-maps\maps\my.bsp", "x");
Put(@"other\server\mine.luau", "x");
Game.Setup(stock);
Check(File.ReadAllText(maps) == "mine" && Ini.Get(Game.Config, "Mods", "progression") == "1", "choices are kept");
Check(!Has(@"progression\server\gone.luau") && File.ReadAllText(Path.Combine(Game.Mods, @"progression\server\kept.luau")) == "newer",
      "built-in scripts are those of this version");
Check(Has(@"progression\config.ini") && Has(@"once-bundled\server\a.luau") && Has(@"source-maps\maps\my.bsp") && Has(@"other\server\mine.luau"), "everything else is left alone");
Check(before.SequenceEqual(Snapshot()), "the Steam install is untouched");

// torn banner woke up and chose violence
var (theirExe, ourExe) = (Path.Combine(bin, "NMRiH2-Win64-Shipping.exe"), Path.Combine(copy, "NMRiH2-Win64-Shipping.exe"));
var known = File.ReadAllBytes(theirExe);
var newer = (byte[])known.Clone();
newer[0x88]++;
File.WriteAllBytes(theirExe, newer);
File.WriteAllText(Path.Combine(bin, @"sub\a.dll"), "newer");
Game.Setup(stock);
Check(!Game.Supported(stock) && Game.Supported(), "an unknown version is recognised, our copy still works");
Check(File.ReadAllBytes(ourExe).SequenceEqual(known) && File.ReadAllText(Path.Combine(copy, @"sub\a.dll")) == "a",
      "nothing of an unknown version is copied");
File.Delete(ourExe);
Game.Setup(stock);
Check(!File.Exists(ourExe) && !Game.Supported(), "a first setup does not copy an unknown version");
File.WriteAllBytes(theirExe, known[..0x40]);
Check(!Game.Supported(stock), "half an exe is not supported");
File.WriteAllBytes(ourExe, newer);
File.SetLastWriteTimeUtc(ourExe, DateTime.UtcNow.AddDays(-1));  // or both land on the same tick and nothing gets copied
Check(!Game.Supported(), "an unknown copy is not supported");
File.WriteAllBytes(theirExe, known);
Game.Setup(stock);
Check(Game.Supported() && File.ReadAllText(Path.Combine(copy, @"sub\a.dll")) == "newer", "a known version is copied again");

string Uses(string culture) { Lang.Use(culture); return Lang.All[Lang.Current].Code; }
Check(Uses("es-AR") == "es" && Uses("zh-CN") == "zh-Hans" && Uses("pt-PT") == "pt-BR" && Uses("ja-JP") == "en" && Uses("ru") == "ru", "a language the game doesn't have goes to the closest one, or english");
Lang.Use("de");
Check(Lang.T("PLAY") == "SPIELEN" && Lang.T("* of * MB", 1, 2) == "1 von 2 MB" && Lang.T("nothing *", 3) == "nothing 3", "texts are translated, or stay english");
Lang.Use("en");
Check(Lang.T("PLAY") == "PLAY", "and back");
Updates.Run(Check);
Console.WriteLine($"launcher: {fail} failures");
return fail == 0 ? 0 : 1;
