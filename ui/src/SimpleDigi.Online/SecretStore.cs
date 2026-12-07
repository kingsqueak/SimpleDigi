using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

namespace SimpleDigi.Online;

/// <summary>
/// Where the passwords and keys of the online logs are kept: the system's own
/// store, never a settings file. Each secret has a name ("qrz.password",
/// "qrz.apikey", "eqsl.password", "hamqth.password") under one service,
/// "SimpleDigi".
/// </summary>
public interface ISecretStore
{
    /// <summary>What it is, for the user: "the macOS Keychain" and the like.</summary>
    string Name { get; }
    /// <summary>False when this system has no store the program can use (it says why in <see cref="Problem"/>).</summary>
    bool Available { get; }
    string Problem { get; }
    /// <summary>The secret, or null when none is kept.</summary>
    string? Get(string name);
    /// <summary>Keeps a secret; an empty one removes it. Throws <see cref="SecretStoreException"/> when the store refuses.</summary>
    void Set(string name, string value);
}

public sealed class SecretStoreException(string message) : Exception(message);

public static class SecretStore
{
    public const string Service = "SimpleDigi";

    /// <summary>The store of the system this runs on.</summary>
    public static ISecretStore ForThisSystem(string service = Service)
    {
        if (OperatingSystem.IsMacOS()) return new MacKeychain(service);
        if (OperatingSystem.IsWindows()) return new WindowsCredentials(service);
        return new SecretTool(service);
    }
}

/// <summary>Kept in memory only: for tests, and for a session whose system has no store.</summary>
public sealed class MemorySecretStore : ISecretStore
{
    private readonly Dictionary<string, string> _d = new(StringComparer.Ordinal);
    public string Name => "memory (until the program closes)";
    public bool Available => true;
    public string Problem => "";
    public string? Get(string name) => _d.TryGetValue(name, out var v) ? v : null;
    public void Set(string name, string value)
    {
        if (string.IsNullOrEmpty(value)) _d.Remove(name);
        else _d[name] = value;
    }
}

/// <summary>macOS: generic passwords in the login keychain, through the Security
/// framework (service "SimpleDigi", account the secret's name). Keychain Access
/// shows and can delete them.</summary>
internal sealed class MacKeychain(string service) : ISecretStore
{
    private const string Sec = "/System/Library/Frameworks/Security.framework/Security";
    private const string Cf = "/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation";
    private const int ErrSecItemNotFound = -25300;

    [DllImport(Sec)]
    private static extern int SecKeychainFindGenericPassword(IntPtr keychainOrArray,
        uint serviceNameLength, byte[] serviceName, uint accountNameLength, byte[] accountName,
        out uint passwordLength, out IntPtr passwordData, out IntPtr itemRef);

    [DllImport(Sec)]
    private static extern int SecKeychainAddGenericPassword(IntPtr keychain,
        uint serviceNameLength, byte[] serviceName, uint accountNameLength, byte[] accountName,
        uint passwordLength, byte[] passwordData, out IntPtr itemRef);

    [DllImport(Sec)]
    private static extern int SecKeychainItemModifyAttributesAndData(IntPtr itemRef, IntPtr attrList, uint length, byte[] data);

    [DllImport(Sec)]
    private static extern int SecKeychainItemDelete(IntPtr itemRef);

    [DllImport(Sec)]
    private static extern int SecKeychainItemFreeContent(IntPtr attrList, IntPtr data);

    [DllImport(Cf)]
    private static extern void CFRelease(IntPtr cf);

    private readonly byte[] _service = Encoding.UTF8.GetBytes(service);

    public string Name => "the macOS Keychain";
    public bool Available => true;
    public string Problem => "";

    private int Find(string name, out string? value, out IntPtr item)
    {
        var acct = Encoding.UTF8.GetBytes(name);
        int rc = SecKeychainFindGenericPassword(IntPtr.Zero, (uint)_service.Length, _service, (uint)acct.Length, acct,
            out var len, out var data, out item);
        value = null;
        if (rc == 0)
        {
            var b = new byte[len];
            if (len > 0) Marshal.Copy(data, b, 0, (int)len);
            value = Encoding.UTF8.GetString(b);
            SecKeychainItemFreeContent(IntPtr.Zero, data);
        }
        return rc;
    }

    public string? Get(string name)
    {
        int rc = Find(name, out var v, out var item);
        if (item != IntPtr.Zero) CFRelease(item);
        if (rc == 0) return v;
        if (rc == ErrSecItemNotFound) return null;
        throw new SecretStoreException($"The Keychain would not give {name} (error {rc})");
    }

    public void Set(string name, string value)
    {
        int rc = Find(name, out _, out var item);
        try
        {
            if (string.IsNullOrEmpty(value))
            {
                if (rc == 0 && (rc = SecKeychainItemDelete(item)) != 0)
                    throw new SecretStoreException($"The Keychain would not remove {name} (error {rc})");
                return;
            }
            var data = Encoding.UTF8.GetBytes(value);
            if (rc == 0)
            {
                rc = SecKeychainItemModifyAttributesAndData(item, IntPtr.Zero, (uint)data.Length, data);
            }
            else
            {
                var acct = Encoding.UTF8.GetBytes(name);
                rc = SecKeychainAddGenericPassword(IntPtr.Zero, (uint)_service.Length, _service, (uint)acct.Length, acct,
                    (uint)data.Length, data, out var added);
                if (added != IntPtr.Zero) CFRelease(added);
            }
            if (rc != 0) throw new SecretStoreException($"The Keychain would not keep {name} (error {rc})");
        }
        finally
        {
            if (item != IntPtr.Zero) CFRelease(item);
        }
    }
}

/// <summary>Windows: generic credentials in the Credential Manager, named
/// "SimpleDigi/&lt;name&gt;".</summary>
internal sealed class WindowsCredentials(string service) : ISecretStore
{
    private const uint CredTypeGeneric = 1;
    private const uint CredPersistLocalMachine = 2;
    private const int ErrorNotFound = 1168;

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct Credential
    {
        public uint Flags;
        public uint Type;
        public IntPtr TargetName;
        public IntPtr Comment;
        public System.Runtime.InteropServices.ComTypes.FILETIME LastWritten;
        public uint CredentialBlobSize;
        public IntPtr CredentialBlob;
        public uint Persist;
        public uint AttributeCount;
        public IntPtr Attributes;
        public IntPtr TargetAlias;
        public IntPtr UserName;
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "CredReadW")]
    private static extern bool CredRead(string target, uint type, uint flags, out IntPtr credential);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "CredWriteW")]
    private static extern bool CredWrite(ref Credential credential, uint flags);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "CredDeleteW")]
    private static extern bool CredDelete(string target, uint type, uint flags);

    [DllImport("advapi32.dll")]
    private static extern void CredFree(IntPtr buffer);

    public string Name => "the Windows Credential Manager";
    public bool Available => true;
    public string Problem => "";

    private string Target(string name) => service + "/" + name;

    public string? Get(string name)
    {
        if (!CredRead(Target(name), CredTypeGeneric, 0, out var p))
        {
            int err = Marshal.GetLastWin32Error();
            if (err == ErrorNotFound) return null;
            throw new SecretStoreException($"The Credential Manager would not give {name} (error {err})");
        }
        try
        {
            var c = Marshal.PtrToStructure<Credential>(p);
            var b = new byte[c.CredentialBlobSize];
            if (b.Length > 0) Marshal.Copy(c.CredentialBlob, b, 0, b.Length);
            return Encoding.UTF8.GetString(b);
        }
        finally { CredFree(p); }
    }

    public void Set(string name, string value)
    {
        if (string.IsNullOrEmpty(value))
        {
            if (!CredDelete(Target(name), CredTypeGeneric, 0) && Marshal.GetLastWin32Error() is var err && err != ErrorNotFound)
                throw new SecretStoreException($"The Credential Manager would not remove {name} (error {err})");
            return;
        }
        var data = Encoding.UTF8.GetBytes(value);
        var target = Marshal.StringToHGlobalUni(Target(name));
        var user = Marshal.StringToHGlobalUni(name);
        var blob = Marshal.AllocHGlobal(data.Length);
        try
        {
            Marshal.Copy(data, 0, blob, data.Length);
            var c = new Credential
            {
                Type = CredTypeGeneric, TargetName = target, UserName = user,
                CredentialBlobSize = (uint)data.Length, CredentialBlob = blob, Persist = CredPersistLocalMachine,
            };
            if (!CredWrite(ref c, 0))
                throw new SecretStoreException($"The Credential Manager would not keep {name} (error {Marshal.GetLastWin32Error()})");
        }
        finally
        {
            Marshal.FreeHGlobal(blob);
            Marshal.FreeHGlobal(user);
            Marshal.FreeHGlobal(target);
        }
    }
}

/// <summary>Linux and the BSDs: the desktop's Secret Service (GNOME Keyring,
/// KWallet) through libsecret's <c>secret-tool</c>. The secret goes through its
/// standard input, never on a command line.</summary>
internal sealed class SecretTool(string service) : ISecretStore
{
    private bool? _found;
    private string _problem = "";

    public string Name => "the desktop's keyring (Secret Service)";

    public bool Available
    {
        get
        {
            if (_found is { } f) return f;
            try
            {
                var (rc, _, _) = Run(["--version"], null);
                _found = rc == 0;
                // secret-tool has no --version on older versions: it prints its usage and exits 2.
                if (rc == 2) _found = true;
            }
            catch (Exception e) when (e is System.ComponentModel.Win32Exception or IOException)
            {
                _found = false;
            }
            if (_found == false)
                _problem = "secret-tool is not installed: install libsecret-tools (Debian, Ubuntu) or libsecret (Fedora, Arch) to keep the logins in the desktop's keyring.";
            return _found.Value;
        }
    }

    public string Problem => Available ? "" : _problem;

    private static (int, string, string) Run(string[] args, string? input)
    {
        var psi = new ProcessStartInfo("secret-tool")
        {
            RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false,
        };
        foreach (var a in args) psi.ArgumentList.Add(a);
        using var p = Process.Start(psi)!;
        if (input != null) p.StandardInput.Write(input);
        p.StandardInput.Close();
        var outTask = p.StandardOutput.ReadToEndAsync();
        var errTask = p.StandardError.ReadToEndAsync();   // reading to the end first would never time out
        if (!p.WaitForExit(15000)) { try { p.Kill(); } catch (InvalidOperationException) { } throw new IOException("secret-tool did not answer"); }
        return (p.ExitCode, outTask.Result, errTask.Result);
    }

    public string? Get(string name)
    {
        if (!Available) throw new SecretStoreException(_problem);
        var (rc, output, err) = Run(["lookup", "service", service, "account", name], null);
        if (rc == 0) return output.TrimEnd('\n');
        if (output.Length == 0 && err.Trim().Length == 0) return null;   // not there: exit 1 and nothing said
        throw new SecretStoreException($"The keyring would not give {name}: {err.Trim()}");
    }

    public void Set(string name, string value)
    {
        if (!Available) throw new SecretStoreException(_problem);
        var (rc, _, err) = string.IsNullOrEmpty(value)
            ? Run(["clear", "service", service, "account", name], null)
            : Run(["store", "--label", $"{service} {name}", "service", service, "account", name], value);
        if (rc == 0) return;
        if (!string.IsNullOrEmpty(value))
            throw new SecretStoreException($"The keyring would not keep {name}: {err.Trim()}");
        if (err.Trim().Length > 0)   // silent: there was nothing to remove
            throw new SecretStoreException($"The keyring would not remove {name}: {err.Trim()}");
    }
}
