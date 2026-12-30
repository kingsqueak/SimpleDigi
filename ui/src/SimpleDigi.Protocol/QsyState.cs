namespace SimpleDigi.Protocol;

/// <summary>Visibility, enabled state and tooltip rules for the sound-card QSY button.</summary>
public static class QsyState
{
    public static bool IsSoundCard(string audioSource, string audioState) =>
        audioSource == "soundcard" && audioState == "running";

    public static bool CanQsy(string audioSource, string audioState, bool rigConnected, double rigFrequencyHz, bool isControl, bool onAir) =>
        IsSoundCard(audioSource, audioState) && rigConnected && rigFrequencyHz > 0 && isControl && !onAir;

    public static string ToolTip(bool isControl, bool onAir, bool rigConnected, double rigFrequencyHz, int sweetSpotHz, string undoSummary)
    {
        if (!isControl) return "Monitor only: cannot tune the radio.";
        if (onAir) return "QSY is not available while transmitting.";
        if (!rigConnected || rigFrequencyHz <= 0)
            return $"Move the tuned signal to the sweet spot ({sweetSpotHz} Hz) via CAT. Needs CAT rig control connected (Settings → Rig Control).";
        return undoSummary.Length > 0
            ? $"Move the tuned signal to the sweet spot ({sweetSpotHz} Hz) via CAT. Right-click to return to {undoSummary}."
            : $"Move the tuned signal to the sweet spot ({sweetSpotHz} Hz) via CAT. Right-click after a QSY to return to the previous frequency.";
    }
}
