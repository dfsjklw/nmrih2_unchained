using System.IO;

namespace Unchained;

/// <summary>the [Launcher] part of files\core\lang\*.ini, by its english text. a * stands for a value</summary>
static class Lang
{
    /// <summary>what the game itself comes in</summary>
    public static readonly (string Code, string Name)[] All =
    [
        ("en", "English"), ("de", "Deutsch"), ("es", "Español"), ("fr", "Français"), ("it", "Italiano"),
        ("pt-BR", "Português (Brasil)"), ("ru", "Русский"), ("zh-Hans", "简体中文"),
    ];

    static Dictionary<string, string> texts = [];

    public static int Current { get; private set; }

    /// <param name="name">any culture. es-AR ends up as es, zh-CN as zh-Hans</param>
    public static void Use(string name)
    {
        Current = Array.FindIndex(All, l => l.Code.Equals(name, StringComparison.OrdinalIgnoreCase));
        if (Current < 0) Current = Math.Max(0, Array.FindIndex(All, l => l.Code[..2] == name.Split('-')[0].ToLowerInvariant()));
        var file = Path.Combine(Game.Files, "core", "lang", All[Current].Code + ".ini");
        texts = !File.Exists(file) ? [] : File.ReadLines(file).Select(l => l.Trim())
            .SkipWhile(l => l != "[Launcher]").Skip(1).TakeWhile(l => !l.StartsWith('['))
            .Select(l => l.Split('=', 2)).Where(p => p.Length == 2 && p[1] != "").DistinctBy(p => p[0]).ToDictionary(p => p[0], p => p[1]);
    }

    public static string T(string english, params object[] values)
    {
        var parts = texts.GetValueOrDefault(english, english).Split('*');
        return parts[0] + string.Concat(parts.Skip(1).Select((p, i) => values.ElementAtOrDefault(i) + p));
    }
}
