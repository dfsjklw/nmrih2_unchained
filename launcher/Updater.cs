using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;

namespace Unchained;

record Release(Version Version, string Page, string Author, string Notes, Download? Zip);

record Download(string Url, long Size, string Sha256);

/// <summary>brings everything next to the exe up to date. never goes near the game folder, Setup does that</summary>
sealed class Updater(string home, string api = Updater.Api, string downloads = Updater.Downloads)
{
    const string Repo = "dysphie/nmrih2_unchained";
    const string Api = $"https://api.github.com/repos/{Repo}/releases";
    const string Downloads = $"https://github.com/{Repo}/releases/download/";
    const string Zip = "NMRiH2.Unchained.zip";
    const string InstalledFile = "files/installed.json";
    static readonly TimeSpan Patience = TimeSpan.FromSeconds(20);

    static readonly HttpClient Http = new() { Timeout = Patience, DefaultRequestHeaders = { { "User-Agent", "Unchained-Launcher" } } };

    readonly string work = Path.Combine(home, "update");
    string Journal => Path.Combine(work, "journal.json");

    string At(string path) => Path.Combine(home, path);
    string New(string path) => Path.Combine(work, "new", path);
    string Old(string path) => Path.Combine(work, "old", path);
    string Failed(string path) => Path.Combine(work, "failed", path);

    /// <summary>null for a copy from before the launcher could update, or one somebody broke</summary>
    public Manifest? Installed()
    {
        try { return Manifest.Read(File.ReadAllText(At(InstalledFile))); }
        catch (Exception x) when (x is IOException or InvalidDataException) { return null; }
    }

    /// <summary>newest first</summary>
    public async Task<List<Release>> Releases(CancellationToken stop)
    {
        using var json = JsonDocument.Parse(await Get(api + "?per_page=100", stop));
        var found = new List<Release>();
        foreach (var r in json.RootElement.EnumerateArray())
        {
            if (Manifest.Number(r.GetProperty("tag_name").GetString()) is not { } version || r.GetProperty("prerelease").GetBoolean()) continue;
            var zip = r.GetProperty("assets").EnumerateArray()
                .Where(a => a.GetProperty("name").GetString() == Zip && a.GetProperty("digest").GetString()?.StartsWith("sha256:") == true)
                .Select(a => new Download(a.GetProperty("browser_download_url").GetString()!, a.GetProperty("size").GetInt64(), a.GetProperty("digest").GetString()![7..])).FirstOrDefault();
            found.Add(new Release(version, $"https://github.com/{Repo}/releases/tag/{r.GetProperty("tag_name")}", r.GetProperty("author").GetProperty("login").GetString()!, r.GetProperty("body").GetString() ?? "", zip));
        }
        return [.. found.OrderByDescending(r => r.Version)];
    }

    /// <summary>the release to install, or null when there's nothing to do</summary>
    public Release? Find(List<Release> releases)
    {
        if (releases.Find(r => r.Zip != null) is not { } newest) return null;
        var here = Installed();
        var version = Manifest.Number(here?.Version);
        if (version > newest.Version || version == newest.Version && !Damaged(here!)) return null;
        return newest.Zip!.Url.StartsWith(downloads, StringComparison.Ordinal) ? newest : throw new InvalidDataException("GitHub sent an unexpected address.");
    }

    bool Damaged(Manifest here) => here.Files.Any(f => !Manifest.Extra(f.Key) && !Has(f.Key, f.Value));

    bool Has(string path, string hash) => File.Exists(At(path)) && Sha256(At(path)) == hash;

    static string Sha256(string file)
    {
        using var f = File.OpenRead(file);
        return Convert.ToHexStringLower(SHA256.HashData(f));
    }

    /// <param name="ready">waited for when only the swap is left, so nothing changes under a running game</param>
    /// <returns>whether the launcher itself is new</returns>
    public async Task<bool> Install(Release target, Action<long, long> progress, Func<Task> ready, CancellationToken stop)
    {
        if (File.Exists(Journal)) Recover();  // or its backups would go
        var zip = target.Zip!;
        Directory.CreateDirectory(work);
        foreach (var file in Directory.GetFiles(work, "*.part"))
            if (file != PartOf(zip)) File.Delete(file);
        await Load(zip, n => progress(n, zip.Size), stop);
        await ready();
        stop.ThrowIfCancellationRequested();
        return await Task.Run(() =>
        {
            foreach (var dir in new[] { "new", "old", "failed" })
                if (Directory.Exists(Path.Combine(work, dir))) Directory.Delete(Path.Combine(work, dir), true);
            var there = Unpack(zip);
            var here = Installed()?.Files ?? [];
            string[] put = [.. there.Files.Where(f => !Has(f.Key, f.Value) && !(Manifest.Extra(f.Key) && here.GetValueOrDefault(f.Key) == f.Value)).Select(f => f.Key)];
            try { Swap([.. put, InstalledFile], [.. here.Keys.Except(there.Files.Keys, StringComparer.OrdinalIgnoreCase)]); }
            catch
            {
                Recover();
                throw;
            }
            File.Delete(Journal);  // from here on it's the new version
            File.Delete(PartOf(zip));
            Clean();
            return put.Any(p => p.EndsWith(".exe"));
        }, CancellationToken.None);
    }

    string PartOf(Download c) => Path.Combine(work, c.Sha256 + ".part");

    async Task Load(Download c, Action<long> progress, CancellationToken stop)
    {
        var file = PartOf(c);
        var resumed = File.Exists(file);
        while (true)
        {
            await Fetch(c, file, progress, stop);
            if (new FileInfo(file).Length == c.Size && Sha256(file) == c.Sha256) return;
            File.Delete(file);
            if (!resumed) throw new InvalidDataException(Lang.T("The download is damaged."));
            resumed = false;  // maybe only the old half was bad
        }
    }

    static async Task Fetch(Download c, string file, Action<long> progress, CancellationToken stop)
    {
        await using var to = new FileStream(file, FileMode.OpenOrCreate);
        to.Seek(0, SeekOrigin.End);
        if (to.Position >= c.Size) return;
        using var ask = new HttpRequestMessage(HttpMethod.Get, c.Url);
        if (to.Position > 0) ask.Headers.Range = new RangeHeaderValue(to.Position, null);
        using var answer = await Send(ask, stop);
        if (answer.Content.Headers.ContentRange?.From != to.Position) to.SetLength(0);  // it starts over
        await using var from = await answer.Content.ReadAsStreamAsync(stop);
        var buffer = new byte[1 << 16];
        using var stalled = CancellationTokenSource.CreateLinkedTokenSource(stop);
        while (true)
        {
            stalled.CancelAfter(Patience);
            int n;
            try { n = await from.ReadAsync(buffer, stalled.Token); }
            catch (Exception x) when (x is IOException || x is OperationCanceledException && !stop.IsCancellationRequested) { n = 0; }
            if (n == 0) break;
            await to.WriteAsync(buffer.AsMemory(0, n), stop);
            progress(to.Position);
            if (to.Position > c.Size) break;
        }
        if (to.Position < c.Size) throw new IOException(Lang.T("The download stopped."));
    }

    static async Task<string> Get(string url, CancellationToken stop)
    {
        using var answer = await Send(new HttpRequestMessage(HttpMethod.Get, url), stop);
        return await answer.Content.ReadAsStringAsync(stop);
    }

    static async Task<HttpResponseMessage> Send(HttpRequestMessage ask, CancellationToken stop)
    {
        HttpResponseMessage answer;
        try { answer = await Http.SendAsync(ask, HttpCompletionOption.ResponseHeadersRead, stop); }
        catch (Exception x) when (x is HttpRequestException || x is OperationCanceledException && !stop.IsCancellationRequested)
        {
            throw new IOException(Lang.T("Can't reach GitHub."), x);
        }
        if (answer.IsSuccessStatusCode) return answer;
        using (answer)
            throw new IOException(answer.StatusCode switch
            {
                HttpStatusCode.Forbidden or HttpStatusCode.TooManyRequests => Lang.T("GitHub allows 60 checks an hour. Try again later."),
                HttpStatusCode.NotFound => Lang.T("The release is missing files on GitHub."),
                _ => Lang.T("GitHub answered with error *.", (int)answer.StatusCode),
            });
    }

    /// <summary>only takes what its list has, and that only has safe paths</summary>
    Manifest Unpack(Download c)
    {
        using var zip = ZipFile.OpenRead(PartOf(c));
        if (zip.GetEntry(InstalledFile) is not { } list) throw new InvalidDataException("The download is missing files.");
        using var text = new StreamReader(list.Open());
        var there = Manifest.Read(text.ReadToEnd());
        foreach (var entry in zip.Entries)
        {
            var to = New(entry == list || there.Files.ContainsKey(entry.FullName) ? entry.FullName : throw new InvalidDataException("The download holds a file it shouldn't."));
            Directory.CreateDirectory(Path.GetDirectoryName(to)!);
            entry.ExtractToFile(to);
            if (entry != list && Sha256(to) != there.Files[entry.FullName]) throw new InvalidDataException(Lang.T("The download is damaged."));
        }
        if (zip.Entries.Count != there.Files.Count + 1) throw new InvalidDataException("The download is missing files.");
        return there;
    }

    /// <summary>until the journal is deleted, Recover can undo this</summary>
    internal void Swap(string[] put, string[] gone)
    {
        var existed = put.Concat(gone).ToDictionary(p => p, p => File.Exists(At(p)));
        using (var f = File.Create(Journal + ".tmp"))
        {
            JsonSerializer.Serialize(f, existed);
            f.Flush(true);
        }
        File.Move(Journal + ".tmp", Journal, true);
        foreach (var (path, there) in existed)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(Old(path))!);
            Directory.CreateDirectory(Path.GetDirectoryName(At(path))!);
            if (!there && put.Contains(path)) File.Move(New(path), At(path));
            else if (put.Contains(path)) File.Replace(New(path), At(path), Old(path));  // windows is fine with this for a running exe
            else if (there) File.Move(At(path), Old(path));
        }
    }

    /// <summary>puts the old files back if an update didn't get to its end</summary>
    /// <returns>whether the launcher was one of them</returns>
    public bool Recover()
    {
        if (!File.Exists(Journal))
        {
            Clean();
            return false;
        }
        var launcher = false;
        foreach (var (path, existed) in JsonSerializer.Deserialize<Dictionary<string, bool>>(File.ReadAllText(Journal))!)
        {
            if (!File.Exists(existed ? Old(path) : At(path))) continue;  // didn't get that far
            Directory.CreateDirectory(Path.GetDirectoryName(Failed(path))!);
            if (File.Exists(At(path))) File.Move(At(path), Failed(path), true);
            if (existed) File.Move(Old(path), At(path));
            launcher |= !path.Contains('/') && path.EndsWith(".exe");
        }
        File.Delete(Journal);
        return launcher;
    }

    /// <summary>half a download stays, to be continued</summary>
    void Clean()
    {
        foreach (var dir in new[] { "new", "old", "failed" })
            try { Directory.Delete(Path.Combine(work, dir), true); }
            catch (Exception x) when (x is IOException or UnauthorizedAccessException) { /* not there, or the old launcher is still closing */ }
        try { Directory.Delete(work); }
        catch (IOException) { /* not empty */ }
    }
}
