namespace SimpleDigi.Macros;

/// <summary>Which files a macro's &lt;FILE:name&gt; may send: only those in the
/// macros folder. A macro file from someone else must not be able to transmit
/// any file on the computer.</summary>
public static class MacroFiles
{
    public const int MaxPerMacro = 20;

    /// <summary>The path of <paramref name="name"/> inside <paramref name="folder"/>,
    /// or null when it points anywhere else.</summary>
    public static string? Resolve(string folder, string name)
    {
        if (name.Length == 0 || Path.IsPathRooted(name) || name.Split('/', '\\').Contains("..")) return null;
        return Path.Combine(folder, name);
    }
}
