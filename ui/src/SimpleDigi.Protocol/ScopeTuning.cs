using System.Numerics;

namespace SimpleDigi.Protocol;

/// <summary>What the tuning scope says about the signal, in a form a display
/// can turn into a few plain words.</summary>
public enum TuneState
{
    /// <summary>Nothing to say (no data yet, or a mode without a tuning hint).</summary>
    None,
    /// <summary>No signal of this mode under the decoder.</summary>
    NoSignal,
    /// <summary>On the signal.</summary>
    Tuned,
    /// <summary>The decoder is above the signal: move it lower (left on the waterfall).</summary>
    TuneLower,
    /// <summary>The decoder is below the signal: move it higher (right on the waterfall).</summary>
    TuneHigher,
    /// <summary>A signal is there, but weak or unsteady.</summary>
    Weak,
}

/// <param name="State">The verdict.</param>
/// <param name="TiltDeg">RTTY: how far the cross leans, degrees, positive
/// when the decoder is above the signal. 0 for the other modes.</param>
/// <param name="Quality">0 to 1: how clean the pattern is.</param>
public readonly record struct TuneHint(TuneState State, double TiltDeg, double Quality)
{
    public static readonly TuneHint Nothing = new(TuneState.None, 0, 0);
    public bool IsGood => State == TuneState.Tuned;
    public bool IsOff => State is TuneState.TuneLower or TuneState.TuneHigher or TuneState.Weak;
}

/// <summary>
/// Reads the engine's scope frames for what an operator wants to know: is the
/// signal tuned in, and if not, which way to go.
///
/// RTTY's scope is the crossed ellipses: mark lies along the horizontal line,
/// space along the vertical one. The modem turns the whole picture by its
/// measured frequency error (a full turn for an error of one shift, so 45
/// degrees is about 21 Hz at 170 Hz shift), counter-clockwise when the
/// decoder sits above the signal. The lean of the cross is therefore the
/// tuning error, and a picture with no cross in it is no RTTY signal.
///
/// Both lines of a cross turned by θ lie at θ or θ + 90°, so z⁴ of every
/// point has the angle 4θ: the sum of z⁴ gives the lean.
///
/// How much of the picture is a cross is the size of that sum against the
/// sum of |z|⁴: measured with the engine, 0.9 and more on an RTTY signal
/// (also at 3 dB S/N), 0.3 to 0.7 on band noise, frame by frame, and less
/// once averaged, since noise leans a different way each time. But a
/// steady carrier or a PSK signal under one tone filter draws as clean a
/// line as RTTY does, so the modem's signal quality, which the caller
/// passes in, must agree too.
/// </summary>
public sealed class RttyTuning
{
    /// <summary>Within this lean the signal prints well: about 4 Hz at 170 Hz shift.</summary>
    public const double TunedDeg = 7;
    /// <summary>How much of the picture must be a cross to call it a signal.</summary>
    public const double CrossMin = 0.75;
    /// <summary>Points this close to the middle are an empty scope.</summary>
    public const double EmptyRms = 0.05;

    private Complex _z4;        // running sum of z⁴
    private double _m4, _m2;    // running sums of |z|⁴ and |z|²
    private double _weight;
    private TuneState _state = TuneState.None;

    public void Reset() { _z4 = 0; _m4 = _m2 = _weight = 0; _state = TuneState.None; }

    /// <summary>Takes one xy frame (pairs: real, imaginary) and gives the
    /// verdict over the last few frames. <paramref name="signal"/>: the
    /// modem's signal quality says a signal is there.</summary>
    public TuneHint Add(ReadOnlySpan<float> xy, bool signal = true)
    {
        Complex z4 = 0; double m4 = 0, m2 = 0; int n = xy.Length / 2;
        for (int i = 0; i < n; i++)
        {
            double x = xy[2 * i], y = xy[2 * i + 1];
            double r2 = x * x + y * y;
            // (x + iy)⁴
            double re2 = x * x - y * y, im2 = 2 * x * y;
            z4 += new Complex(re2 * re2 - im2 * im2, 2 * re2 * im2);
            m4 += r2 * r2;
            m2 += r2;
        }
        if (n > 0) { z4 /= n; m4 /= n; m2 /= n; }
        // Each frame holds a long stretch of signal already (the modem's
        // whole pipe), so a light average is enough to keep the words still.
        const double keep = 0.85;
        _z4 = _z4 * keep + z4; _m4 = _m4 * keep + m4; _m2 = _m2 * keep + m2; _weight = _weight * keep + 1;

        double rms = Math.Sqrt(_m2 / _weight);
        double cross = _m4 > 0 ? _z4.Magnitude / _m4 : 0;
        double tilt = Math.Atan2(_z4.Imaginary, _z4.Real) / 4 * 180 / Math.PI;
        bool had = _state is TuneState.Tuned or TuneState.TuneLower or TuneState.TuneHigher;
        if (rms < EmptyRms || !signal || cross < (had ? CrossMin - 0.07 : CrossMin)) return Set(TuneState.NoSignal, 0, cross);
        // A little give past the limit, so the words do not flicker.
        double limit = _state == TuneState.Tuned ? TunedDeg + 2 : TunedDeg;
        if (Math.Abs(tilt) <= limit) return Set(TuneState.Tuned, tilt, cross);
        return Set(tilt > 0 ? TuneState.TuneLower : TuneState.TuneHigher, tilt, cross);
    }

    private TuneHint Set(TuneState s, double tilt, double q) { _state = s; return new TuneHint(s, tilt, q); }
}

public static class ScopeTuning
{
    /// <summary>PSK's phase frame: the modem's own measure of how steady the
    /// phase is (0 to 1), and whether it holds a signal.</summary>
    public static TuneHint Psk(double quality, bool locked)
    {
        if (!locked) return new TuneHint(TuneState.NoSignal, 0, quality);
        return new TuneHint(quality >= 0.5 ? TuneState.Tuned : TuneState.Weak, 0, quality);
    }

    /// <summary>The hint in a few plain words, for under the scope. The
    /// arrows point the way the marker should move on the waterfall.</summary>
    /// <summary>RTTY whose two tones are the wrong way round (the engine's rx.inverted).</summary>
    public const string UpsideDown = "Upside down: press REV";

    public static string Words(string family, TuneHint h, bool afc) => (family, h.State) switch
    {
        ("RTTY", TuneState.Tuned) => "Tuned in",
        ("RTTY", TuneState.TuneLower) => afc ? "◀ A little high: AFC is moving onto it" : "◀ Tune lower, or turn AFC on",
        ("RTTY", TuneState.TuneHigher) => afc ? "A little low: AFC is moving onto it ▶" : "Tune higher, or turn AFC on ▶",
        ("RTTY", TuneState.NoSignal) => "No RTTY signal here: click between its two tones",
        (_, TuneState.Tuned) => "Locked on",
        (_, TuneState.Weak) => afc ? "Weak or off tune: click the middle of the signal" : "Weak or off tune: click the middle of the signal, or turn AFC on",
        (_, TuneState.NoSignal) => "No signal locked: click one on the waterfall",
        _ => "",
    };
}
