using System.Text.Json.Nodes;

namespace SimpleDigi.ViewModels;

/// <summary>
/// flmsg, flamp and flarq (PROTOCOL.md "nbems"): the engine talks to them as
/// fldigi does. The window only says what the engine has to say about them: a
/// note (text dropped while transmit is locked, a message saved for flmsg) and
/// why its ports could not be opened (fldigi still running, most often).
/// </summary>
public sealed partial class MainViewModel
{
    private double _nbemsNoteMs;
    private string _nbemsError = "";

    /// <param name="fresh">An event (show what is new) rather than the state at connect (remember it, show only a port problem).</param>
    private void OnNbems(JsonObject e, bool fresh)
    {
        var error = e["error"]?.GetValue<string>() ?? "";
        if (error != _nbemsError)
        {
            _nbemsError = error;
            if (error.Length > 0) Notify("flmsg/flamp/flarq: " + error, error: true);
        }
        var ms = e["noteTimeMs"]?.GetValue<double>() ?? 0;
        if (ms > _nbemsNoteMs)
        {
            _nbemsNoteMs = ms;
            var note = e["note"]?.GetValue<string>() ?? "";
            if (fresh && note.Length > 0) Notify(note, error: e["noteIsProblem"]?.GetValue<bool>() ?? false);
        }
    }
}
