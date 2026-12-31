using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Unchained;

/// <summary>files\installed.json: what's in the release and its hashes</summary>
partial record Manifest(string Version, Dictionary<string, string> Files)
{
    static readonly string[] Extras = ["docs/", "examples/", "licenses/", "README.md", "LICENSE.md"];
    /// <summary>a release doesn't get to write anywhere else</summary>
    static readonly string[] Places = ["NMRiH2 Unchained.exe", "files/core/", "files/mods/", .. Extras];

    static readonly JsonSerializerOptions Options = new(JsonSerializerDefaults.Web)
    {
        RespectNullableAnnotations = true, RespectRequiredConstructorParameters = true,
    };

    /// <summary>v1.4.0 or 1.4.0, null for anything else</summary>
    public static Version? Number(string? tag) => System.Version.TryParse(tag?.TrimStart('v'), out var v) && v.Build >= 0 && v.Revision < 0 ? v : null;

    public static Manifest Read(string json)
    {
        try
        {
            var m = JsonSerializer.Deserialize<Manifest>(json, Options);
            if (m != null && Number(m.Version) != null && m.Files.Count > 0 &&
                m.Files.Keys.Distinct(StringComparer.OrdinalIgnoreCase).Count() == m.Files.Count &&
                m.Files.All(f => Hash().IsMatch(f.Value) && Safe(f.Key) && In(Places, f.Key)))
                return m;
        }
        catch (JsonException) { }
        throw new InvalidDataException("This launcher can't read that release. Download it from GitHub instead.");
    }

    /// <summary>the examples are there to be messed with</summary>
    public static bool Extra(string path) => In(Extras, path);

    static bool In(string[] places, string path) => places.Any(p => p.EndsWith('/') ? path.StartsWith(p) : path == p);

    static bool Safe(string path) =>
        path.IndexOfAny(Path.GetInvalidFileNameChars().Where(c => c != '/').ToArray()) < 0 &&
        path.Split('/').All(part => part != "" && !part.EndsWith('.') && !part.EndsWith(' '));

    [GeneratedRegex("^[0-9a-f]{64}$")]
    private static partial Regex Hash();
}
