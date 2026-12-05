using Avalonia;
using Avalonia.Controls;

namespace SimpleDigi;

/// <summary>Where a window was and how big, kept in ui.json.</summary>
public sealed class WindowPlace
{
    public int X { get; set; }
    public int Y { get; set; }
    public double Width { get; set; }
    public double Height { get; set; }
    public bool Maximized { get; set; }
}

/// <summary>Every window opens where it was last closed, at the size it had
/// (kept by the window's class name). A place that is on no screen any more
/// (a monitor was taken away) is not used: the size alone is.</summary>
public static class WindowMemory
{
    private static UiSettings? s_settings;

    public static void Start(UiSettings settings)
    {
        s_settings = settings;
        Window.WindowOpenedEvent.AddClassHandler<Window>((w, _) => { Restore(w); Watch(w); });
    }

    /// <summary>Before the window is shown: it then opens in place, without a jump.</summary>
    public static void Restore(Window w)
    {
        if (s_settings == null || !s_settings.Windows.TryGetValue(Key(w), out var p)) return;
        if (p.Width >= Math.Max(200, w.MinWidth) && p.Height >= Math.Max(150, w.MinHeight) && w.CanResize)
        {
            w.Width = p.Width;
            w.Height = p.Height;
        }
        var at = new PixelPoint(p.X, p.Y);
        // Its title bar must be within reach on some screen.
        bool onScreen = w.Screens.All.Any(s => s.WorkingArea.Contains(at + new PixelVector(60, 10)));
        if (onScreen)
        {
            w.WindowStartupLocation = WindowStartupLocation.Manual;
            w.Position = at;
        }
        if (p.Maximized) w.WindowState = WindowState.Maximized;
    }

    private static readonly HashSet<Window> s_watched = [];
    private static void Watch(Window w)
    {
        if (!s_watched.Add(w)) return;
        w.Closing += (_, _) => Save(w);
        w.Closed += (_, _) => s_watched.Remove(w);
    }

    public static void Save(Window w)
    {
        if (s_settings == null) return;
        if (!s_settings.Windows.TryGetValue(Key(w), out var p)) s_settings.Windows[Key(w)] = p = new WindowPlace();
        p.Maximized = w.WindowState == WindowState.Maximized;
        if (w.WindowState == WindowState.Normal)
        {
            p.X = w.Position.X;
            p.Y = w.Position.Y;
            p.Width = w.Bounds.Width;
            p.Height = w.Bounds.Height;
        }
        s_settings.Save();
    }

    private static string Key(Window w) => w.GetType().Name;
}
