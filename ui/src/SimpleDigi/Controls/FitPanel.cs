using Avalonia;
using Avalonia.Controls;

namespace SimpleDigi.Controls;

/// <summary>A horizontal row that shows only the children that fit whole;
/// the rest are placed past the right edge, where the panel clips them.</summary>
public sealed class FitPanel : Panel
{
    public static readonly StyledProperty<double> SpacingProperty =
        AvaloniaProperty.Register<FitPanel, double>(nameof(Spacing), 4);

    public double Spacing { get => GetValue(SpacingProperty); set => SetValue(SpacingProperty, value); }

    public FitPanel() => ClipToBounds = true;

    protected override Size MeasureOverride(Size available)
    {
        double w = 0, h = 0;
        foreach (var c in Children)
        {
            c.Measure(Size.Infinity);
            if (w + c.DesiredSize.Width > available.Width) break;
            w += c.DesiredSize.Width + Spacing;
            h = Math.Max(h, c.DesiredSize.Height);
        }
        if (h == 0 && Children.Count > 0) h = Children[0].DesiredSize.Height;
        return new Size(Math.Max(0, w - Spacing), h);
    }

    protected override Size ArrangeOverride(Size final)
    {
        double x = 0;
        bool full = false;
        foreach (var c in Children)
        {
            var d = c.DesiredSize;
            full |= x + d.Width > final.Width;
            double y = (final.Height - d.Height) / 2;
            c.Arrange(full ? new Rect(final.Width + 10, y, d.Width, d.Height) : new Rect(x, y, d.Width, d.Height));
            x += d.Width + Spacing;
        }
        return final;
    }
}
