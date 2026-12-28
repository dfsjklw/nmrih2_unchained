using System.IO;
using System.Runtime.InteropServices;

namespace Unchained;

/// <summary>Same ini functions the game side uses, so both read and write the files identically.</summary>
static class Ini
{
    [DllImport("kernel32", CharSet = CharSet.Unicode)]
    static extern uint GetPrivateProfileStringW(string? section, string? key, string fallback, [Out] char[] buffer, int size, string file);

    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool WritePrivateProfileStringW(string section, string? key, string? value, string file);

    public static string Get(string file, string section, string key)
    {
        var buffer = new char[2048];
        return new string(buffer, 0, (int)GetPrivateProfileStringW(section, key, "", buffer, buffer.Length, file));
    }

    public static void Set(string file, string section, string key, string? value)
    {
        if (!WritePrivateProfileStringW(section, key, value, file)) throw new IOException($"Could not save {file}");
    }
}
