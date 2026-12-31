// updates from a made up github on this pc
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Unchained;

static class Updates
{
    const string Exe = "NMRiH2 Unchained.exe", Dll = "files/core/dsound.dll", Mod = "files/mods/progression/mod.ini", Doc = "examples/a.luau", List = "files/installed.json";
    const string Address = "http://127.0.0.1:47811/";

    static readonly string Home = Path.Combine(Game.Home, "updates");
    static readonly Dictionary<string, byte[]> Web = [];
    static readonly List<string> Asked = [];
    static int status = 200, cut;
    static bool ranges = true;

    static string At(string path) => Path.Combine(Home, path);
    static string Text(string path) => File.Exists(At(path)) ? File.ReadAllText(At(path)) : "";
    static string Hash(byte[] b) => Convert.ToHexStringLower(SHA256.HashData(b));
    static Updater Fresh() => new(Home, Address + "releases", Address + "dl/");

    static void Serve()
    {
        var web = new HttpListener { Prefixes = { Address } };
        web.Start();
        new Thread(() =>
        {
            while (true)
            {
                var c = web.GetContext();
                try { Answer(c); }
                catch { c.Response.Abort(); }
            }
        }) { IsBackground = true }.Start();
    }

    static void Answer(HttpListenerContext c)
    {
        var path = c.Request.Url!.AbsolutePath[1..];
        lock (Asked) Asked.Add(path);
        var r = c.Response;
        if (status != 200 || !Web.TryGetValue(path, out var body))
        {
            r.StatusCode = status != 200 ? status : 404;
            r.Close();
            return;
        }
        var from = 0;
        if (ranges && c.Request.Headers["Range"] is { } range)
        {
            from = int.Parse(range["bytes=".Length..].TrimEnd('-'));
            r.StatusCode = 206;
            r.Headers["Content-Range"] = $"bytes {from}-{body.Length - 1}/{body.Length}";
        }
        r.ContentLength64 = body.Length - from;
        var short_ = cut > 0 && path.EndsWith(".zip");
        r.OutputStream.Write(body, from, short_ ? cut : body.Length - from);
        r.OutputStream.Flush();
        if (short_) r.Abort();
        else r.Close();
    }

    static byte[] Zip(Dictionary<string, string> files)
    {
        var m = new MemoryStream();
        using (var z = new ZipArchive(m, ZipArchiveMode.Create, true))
            foreach (var (name, text) in files)
                using (var s = z.CreateEntry(name).Open()) s.Write(Encoding.UTF8.GetBytes(text));
        return m.ToArray();
    }

    /// <param name="really">what the zip holds, when that's not what its list says</param>
    static Release Make(string version, Dictionary<string, string> files, Dictionary<string, string>? really = null, string? list = null)
    {
        var hashes = files.ToDictionary(f => f.Key, f => Hash(Encoding.UTF8.GetBytes(f.Value)));
        list ??= JsonSerializer.Serialize(new Manifest(version, hashes), JsonSerializerOptions.Web);
        var zip = Zip(new(really ?? files) { [List] = list });
        Web[$"dl/v{version}/x.zip"] = zip;
        return new(Manifest.Number(version)!, "", "", "", new($"{Address}dl/v{version}/x.zip", zip.Length, Hash(zip)));
    }

    static Dictionary<string, string> Files(string version, string exe, string dll, string mod = "mod", string doc = "doc") =>
        new() { [Exe] = exe, [Dll] = dll, ["files/core/" + version + ".txt"] = "x", [Mod] = mod, [Doc] = doc };

    static void Publish(params Release[] releases) =>
        Web["releases"] = JsonSerializer.SerializeToUtf8Bytes(releases.Select(r => new
        {
            tag_name = "v" + r.Version, prerelease = false, author = new { login = "someone" }, body = "- notes " + r.Version,
            assets = new[] { new { name = "NMRiH2.Unchained.zip", browser_download_url = r.Zip!.Url, size = r.Zip.Size, digest = "sha256:" + r.Zip.Sha256 } },
        }).Append(new { tag_name = "v1.0.0", prerelease = false, author = new { login = "someone" }, body = "- old", assets = new[] { new { name = "x.zip", browser_download_url = "", size = 1L, digest = "" } } }));

    static void Install(Release r)
    {
        if (Directory.Exists(Home)) Directory.Delete(Home, true);
        ZipFile.ExtractToDirectory(new MemoryStream(Web[new Uri(r.Zip!.Url).AbsolutePath[1..]]), Home);
    }

    static Release? Find()
    {
        var u = Fresh();
        return u.Find(u.Releases(default).GetAwaiter().GetResult());
    }

    static string Fails(Action what)
    {
        try { what(); }
        catch (AggregateException x) { return x.InnerException!.Message; }
        catch (Exception x) { return x.Message; }
        return "";
    }

    static bool Update(Release to) => Fresh().Install(to, (_, _) => { }, () => Task.CompletedTask, default).GetAwaiter().GetResult();

    static string[] Snapshot() => [.. Directory.GetFiles(Home, "*", SearchOption.AllDirectories).Where(f => !f.StartsWith(At("update"))).Order().Select(f => f + File.ReadAllText(f))];

    public static void Run(Action<bool, string> check)
    {
        Serve();
        check(Manifest.Number("v1.4.0")?.ToString() == "1.4.0" && new[] { "1.4", "1.4.0.1", "v1.4.0-beta", "", null }.All(t => Manifest.Number(t) == null) &&
              Manifest.Number("1.10.0") > Manifest.Number("1.9.9"), "versions are read and ordered");

        var one = Make("1.4.0", Files("1.4.0", "exe 1", "dll 1"));
        var two = Make("1.4.1", Files("1.4.1", "exe 1", "dll 2"));
        Publish(one, two);
        Install(one);
        Directory.CreateDirectory(At("game"));
        File.WriteAllText(At("game/save.json"), "mine");
        File.WriteAllText(At(Doc), "my edit");
        var found = Find()!;
        check(found.Version == two.Version && found.Zip == two.Zip, "the newest release is found");
        lock (Asked) Asked.Clear();
        check(!Update(found) && Text(Dll) == "dll 2" && Text("files/core/1.4.1.txt") == "x" && Text("files/core/1.4.0.txt") == "", "an update puts new files and removes old ones");
        lock (Asked) check(Asked is ["dl/v1.4.1/x.zip"], "with one download");
        check(Text("game/save.json") == "mine" && Text(Doc) == "my edit", "saves and edited examples stay");
        check(Find() == null && !Directory.Exists(At("update")), "then it is up to date, with nothing left behind");

        File.WriteAllText(At(Dll), "broken");
        found = Find()!;
        check(found.Version == two.Version && !Update(found) && Text(Dll) == "dll 2", "a damaged file is repaired");
        File.Delete(At(List));
        check(Find() is { } all && !Update(all) && Text(Doc) == "doc" && Find() == null, "without a list everything is installed again");

        Web["releases"] = Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(Web["releases"]).Replace("\"v1.4.1\",\"prerelease\":false", "\"v1.4.1\",\"prerelease\":true"));
        Install(one);
        check(Find() == null, "a pre-release is nobody's update");
        Publish(one);
        Install(two);
        check(Find() == null, "a newer copy isn't downgraded");
        Publish(one, two);
        check(Fresh().Releases(default).Result.Count == 3, "older releases still have notes");

        // everything that can go wrong
        Install(one);
        var before = Snapshot();
        bool Same() => before.SequenceEqual(Snapshot());
        var half = At("update/" + two.Zip!.Sha256 + ".part");
        cut = 40;
        check(Fails(() => Update(two)).Contains("stopped") && Same() && new FileInfo(half).Length == 40, "an interrupted download changes nothing");
        cut = 0;
        var first = 0L;
        Fresh().Install(two, (n, _) => first = first == 0 ? n : first, () => Task.CompletedTask, default).GetAwaiter().GetResult();
        check(first > 40 && Text(Dll) == "dll 2", "it continues");
        Install(one);
        Directory.CreateDirectory(At("update"));
        File.WriteAllText(half, "garbage");
        check(!Update(two) && Text(Dll) == "dll 2", "or starts over when the first half is bad");
        Install(one);
        Directory.CreateDirectory(At("update"));
        File.WriteAllText(half, "garbage");
        ranges = false;
        check(!Update(two) && Text(Dll) == "dll 2", "or when the server can't continue");
        ranges = true;

        void Refused(Release bad, string says, string what)
        {
            Install(one);
            check(Fails(() => Update(bad)).Contains(says) && Same(), what);
        }
        Release With(Download zip) => two with { Zip = zip };
        Refused(With(two.Zip with { Sha256 = new string('0', 64) }), "damaged", "a wrong checksum is refused");
        Refused(With(two.Zip with { Size = 5 }), "damaged", "so is a wrong size");
        Refused(With(two.Zip with { Url = Address + "dl/none.zip" }), "missing files", "so is a file that isn't there");
        var plain = new Dictionary<string, string> { [Dll] = "dll 3" };
        Refused(Make("1.4.2", plain, new(plain) { ["../../evil.txt"] = "x" }), "shouldn't", "a zip can't write outside its folder");
        Refused(Make("1.4.2", plain, new(plain) { ["files/core/more.dll"] = "x" }), "shouldn't", "or bring files of its own");
        Refused(Make("1.4.2", plain, []), "missing", "or leave some out");
        Refused(Make("1.4.2", plain, new() { [Dll] = "dll 4" }), "damaged", "or change one");
        Refused(Make("1.4.2", new() { ["game/x"] = "x" }), "can't read", "or have a list that names other places");

        bool Reads(string version, string path, string? hash = null) =>
            Fails(() => Manifest.Read(JsonSerializer.Serialize(new Manifest(version, new() { [path] = hash ?? new string('0', 64) }), JsonSerializerOptions.Web))) == "";
        check(Reads("1.4.1", "files/core/lang/a b.ini") && Reads("1.4.1", Exe), "a good list is read");
        check(new[] { "files/core/../../x", "files/core/..", "files/core//x", "/files/core/x", "C:/x", @"files/core/..\x", "files/core/x:y", "files/core/x.", "files/x", "game/Unchained/x", "other.exe" }.All(p => !Reads("1.4.1", p)), "one can't name other places");
        check(!Reads("1.4.1", Dll, "x") && !Reads("new", Dll) && Fails(() => Manifest.Read("{}")) != "" && Fails(() => Manifest.Read("<html>")) != "", "or be nonsense");
        Publish(one, With(two.Zip with { Url = "http://evil.example/x.zip" }));
        check(Fails(() => Find()).Contains("unexpected address"), "other servers are refused");
        Publish(one, two);

        Install(one);
        status = 403;
        check(Fails(() => Find()).Contains("60 checks"), "github's limit is explained");
        status = 500;
        check(Fails(() => Find()).Contains("error 500"), "so is a failing github");
        status = 200;
        check(Fails(() => new Updater(Home, "http://127.0.0.1:47812/", "").Releases(default).Wait()).Contains("Can't reach"), "so is no connection");
        Publish();
        check(Find() == null, "no release is no update");
        Publish(one, two);

        // the swap
        var ready = new TaskCompletionSource();
        var going = Fresh().Install(two, (_, _) => { }, () => ready.Task, default);
        SpinWait.SpinUntil(() => File.Exists(half) && new FileInfo(half).Length == two.Zip.Size, 5000);
        check(!going.IsCompleted && Same(), "nothing changes until the game is closed");
        ready.SetResult();
        check(!going.GetAwaiter().GetResult() && Text(Dll) == "dll 2", "then it does");

        Install(one);
        var three = Make("1.4.2", Files("1.4.2", "exe 3", "dll 3", "mod3"));
        using (File.Open(At(Mod), FileMode.Open, FileAccess.Read, FileShare.Read))  // swapped after the others
            check(Fails(() => Update(three)) != "", "a locked file stops an update");
        check(Same() && !File.Exists(At("update/journal.json")), "and all of it is undone");
        check(Update(three) && Text(Exe) == "exe 3" && Text(Mod) == "mod3", "trying again works");

        Install(one);
        Directory.CreateDirectory(Path.GetDirectoryName(At("update/new/" + Dll))!);
        File.WriteAllText(At("update/new/" + Dll), "half");
        Fresh().Swap([Dll], []);
        check(Update(three) && Text(Dll) == "dll 3" && Text(Exe) == "exe 3", "an update that was never undone is, before the next");

        foreach (var stopAt in new[] { 0, 1, 2, 3 })
        {
            Install(one);
            foreach (var (path, text) in new[] { (Exe, "exe 3"), (Dll, "dll 3"), ("files/core/new.txt", "x") })
            {
                Directory.CreateDirectory(Path.GetDirectoryName(At("update/new/" + path))!);
                File.WriteAllText(At("update/new/" + path), text);
            }
            string[] put = [Exe, Dll, "files/core/new.txt"], gone = ["files/core/1.4.0.txt"];
            Fresh().Swap(put, gone);
            // back to how it looks when the power goes after so many files
            if (stopAt < 3) File.Move(At("update/old/files/core/1.4.0.txt"), At("files/core/1.4.0.txt"));
            if (stopAt < 2) File.Delete(At("files/core/new.txt"));
            if (stopAt < 1) File.Move(At("update/old/" + Dll), At(Dll), true);
            check(Fresh().Recover() && Same() && !Fresh().Recover(), $"a crash after {stopAt + 1} files is undone at the next start");
            check(!Directory.Exists(At("update")), "and cleaned up");
        }
    }
}
