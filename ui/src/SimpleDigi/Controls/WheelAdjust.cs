using System;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Markup.Xaml.MarkupExtensions;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace SimpleDigi.Controls;

/// <summary>
/// Lets the mouse wheel set a slider while the pointer is over it, and shows the value in a
/// small label above the slider while it is being set (by the wheel or by dragging).
/// In XAML: <c>c:WheelAdjust.Step="1" c:WheelAdjust.Readout="Gain {0:0} dB"</c>.
/// Step is how far one notch of the wheel moves the value; without Readout no label shows.
/// </summary>
public static class WheelAdjust
{
    public static readonly AttachedProperty<double> StepProperty =
        AvaloniaProperty.RegisterAttached<Slider, double>("Step", typeof(WheelAdjust));

    public static readonly AttachedProperty<string?> ReadoutProperty =
        AvaloniaProperty.RegisterAttached<Slider, string?>("Readout", typeof(WheelAdjust));

    private static readonly AttachedProperty<State?> StateProperty =
        AvaloniaProperty.RegisterAttached<Slider, State?>("State", typeof(WheelAdjust));

    public static double GetStep(Slider s) => s.GetValue(StepProperty);
    public static void SetStep(Slider s, double value) => s.SetValue(StepProperty, value);
    public static string? GetReadout(Slider s) => s.GetValue(ReadoutProperty);
    public static void SetReadout(Slider s, string? value) => s.SetValue(ReadoutProperty, value);

    /// <summary>How long the label stays after the last change.</summary>
    private static readonly TimeSpan Linger = TimeSpan.FromSeconds(1.2);

    static WheelAdjust()
    {
        StepProperty.Changed.AddClassHandler<Slider>((s, _) => Attach(s));
        ReadoutProperty.Changed.AddClassHandler<Slider>((s, _) => Attach(s));
    }

    private sealed class State
    {
        public bool Pressed;        // the mouse button is down on the slider
        public bool Wheeling;       // the value is changing because of the wheel
        public Popup? Popup;
        public TextBlock? Text;
        public DispatcherTimer? Timer;
    }

    private static void Attach(Slider s)
    {
        if (s.GetValue(StateProperty) is not null) return;
        var st = new State();
        s.SetValue(StateProperty, st);

        s.AddHandler(InputElement.PointerWheelChangedEvent, (_, e) => OnWheel(s, st, e),
            RoutingStrategies.Tunnel | RoutingStrategies.Bubble);
        s.AddHandler(InputElement.PointerPressedEvent, (_, _) => st.Pressed = true,
            RoutingStrategies.Tunnel, handledEventsToo: true);
        s.AddHandler(InputElement.PointerReleasedEvent, (_, _) => st.Pressed = false,
            RoutingStrategies.Tunnel, handledEventsToo: true);
        // The thumb takes the pointer from the part that was pressed, which also reports a lost
        // capture: the press is over only when no part of the slider holds the pointer.
        s.AddHandler(InputElement.PointerCaptureLostEvent,
            (_, e) => st.Pressed = st.Pressed && e.Pointer.Captured is Visual v && (v == s || s.IsVisualAncestorOf(v)),
            RoutingStrategies.Tunnel | RoutingStrategies.Bubble, handledEventsToo: true);
        // While the label shows, the long tip stays away: the two would sit on top of each other.
        s.AddHandler(ToolTip.ToolTipOpeningEvent, (_, e) => { if (st.Popup is { IsOpen: true }) e.Cancel = true; });
        s.DetachedFromVisualTree += (_, _) => { st.Pressed = false; Hide(st); };
        s.PropertyChanged += (_, e) =>
        {
            if (e.Property == RangeBase.ValueProperty && (st.Pressed || st.Wheeling)) Show(s, st);
        };
    }

    private static void OnWheel(Slider s, State st, PointerWheelEventArgs e)
    {
        double step = GetStep(s);
        if (e.Handled || step <= 0 || !s.IsEffectivelyEnabled) return;
        double d = e.Delta.Y != 0 ? e.Delta.Y : e.Delta.X;
        if (d == 0) return;
        e.Handled = true;   // the wheel belongs to the slider here, not to a list around it

        // Wheel up moves the thumb to the right (up, on an upright slider). One wheel event is
        // one step whatever its size, as on the waterfall: macOS reports a single click of a
        // mouse wheel as a fraction of a notch.
        double notches = Math.Sign(d);
        if (s.IsDirectionReversed) notches = -notches;

        // Land on whole steps, so the value reads as round numbers.
        double v = Math.Round(s.Value / step) * step + notches * step;
        v = Math.Clamp(v, s.Minimum, s.Maximum);
        if (v == s.Value) return;
        st.Wheeling = true;
        try { s.SetCurrentValue(RangeBase.ValueProperty, v); }
        finally { st.Wheeling = false; }
    }

    private static void Show(Slider s, State st)
    {
        string? format = GetReadout(s);
        if (string.IsNullOrEmpty(format)) return;

        if (st.Popup is null)
        {
            st.Text = new TextBlock { FontSize = 12 };
            st.Text[!TextBlock.ForegroundProperty] = new DynamicResourceExtension("ToolTipForeground");
            var box = new Border
            {
                Padding = new Thickness(8, 3),
                CornerRadius = new CornerRadius(4),
                BorderThickness = new Thickness(1),
                Child = st.Text,
            };
            box[!Border.BackgroundProperty] = new DynamicResourceExtension("ToolTipBackground");
            box[!Border.BorderBrushProperty] = new DynamicResourceExtension("ToolTipBorderBrush");
            st.Popup = new Popup
            {
                PlacementTarget = s,
                Placement = PlacementMode.Top,
                VerticalOffset = -2,
                HorizontalAlignment = HorizontalAlignment.Center,
                IsLightDismissEnabled = false,
                IsHitTestVisible = false,   // it must not take the pointer from the slider
                Child = box,
            };
            ((ISetLogicalParent)st.Popup).SetParent(s);
            st.Timer = new DispatcherTimer { Interval = Linger };
            st.Timer.Tick += (_, _) => { if (!st.Pressed) Hide(st); };
        }

        st.Text!.Text = string.Format(format, s.Value);
        ToolTip.SetIsOpen(s, false);    // the long tip would sit on top of the label
        if (!st.Popup.IsOpen) st.Popup.IsOpen = true;
        st.Timer!.Stop();
        st.Timer.Start();
    }

    private static void Hide(State st)
    {
        st.Timer?.Stop();
        if (st.Popup is { IsOpen: true } p) p.IsOpen = false;
    }
}
