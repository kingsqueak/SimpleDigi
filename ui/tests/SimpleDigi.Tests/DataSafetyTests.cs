using SimpleDigi.Logbook;
using SimpleDigi.Macros;
using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi
{
    // What UiSettings takes from the program's command line.
    internal static class Program
    {
        public static string? EngineConfig;
        public static int? EnginePort;
    }
}

namespace SimpleDigi.Tests
{
    /// <summary>Nothing the operator has typed or logged is lost quietly.</summary>
    public sealed class DataSafetyTests : IDisposable
    {
        private readonly string _dir = Directory.CreateTempSubdirectory("sd-data").FullName;
        public void Dispose() => Directory.Delete(_dir, true);
        private string P(string name) => Path.Combine(_dir, name);

        private static AdifRecord Qso(string call, string time = "120000")
        {
            var r = new AdifRecord();
            r["CALL"] = call; r["QSO_DATE"] = "20261207"; r["TIME_ON"] = time; r["BAND"] = "20m"; r["MODE"] = "RTTY";
            return r;
        }

        private static string[] Calls(string path) =>
            Adif.ReadFile(path).Records.Select(r => r.Call).Order().ToArray();

        [Fact]
        public void TwoWindowsOnOneLogLoseNothing()
        {
            var path = P("log.adi");
            var a = ContactLog.Open(path);
            a.Add(Qso("K1AA"));
            a.Add(Qso("K2BB"));
            var b = ContactLog.Open(path);
            b.Add(Qso("K3CC"));
            a.Remove([a.Records.Single(r => r.Call == "K1AA")]);   // a has not seen K3CC
            Assert.Equal(["K2BB", "K3CC"], Calls(path));
            b.Save();   // b still holds K1AA, deleted by a: it stays deleted
            Assert.Equal(["K2BB", "K3CC"], Calls(path));
            Assert.True(File.Exists(path + ".bak"));
        }

        [Fact]
        public void AFailedWriteChangesNothing()
        {
            var path = P("log.adi");
            var log = ContactLog.Open(path);
            log.Add(Qso("K1AA"));
            File.WriteAllText(P("other.adi"), Adif.Write(Qso("K9ZZ")));
            Directory.CreateDirectory(path + ".tmp");   // the rewrite cannot be made
            Assert.ThrowsAny<Exception>(() => log.Remove(log.Records.ToList()));
            Assert.ThrowsAny<Exception>(() => log.Merge(P("other.adi")));
            Assert.Equal("K1AA", Assert.Single(log.Records).Call);
        }

        [Fact]
        public void AnUnreadableLogRefusesToBeWritten()
        {
            var log = ContactLog.Unreadable(P("log.adi"), "no permission");
            Assert.Throws<IOException>(() => log.Add(Qso("K1AA")));
            Assert.False(File.Exists(P("log.adi")));
        }

        [Fact]
        public void DamagedAdifIsReadAsFarAsItGoes()
        {
            Assert.Equal(1, Adif.Read("<CALL:2147483647>K1AA <EOR>").Skipped);
            Assert.Equal("K1AA", Assert.Single(Adif.Read("<CALL:4>K1AA").Records).Call);
            // The next contact does not run into the one cut short.
            File.WriteAllText(P("cut.adi"), "<EOH>\n<CALL:4>K1AA");
            ContactLog.Open(P("cut.adi")).Add(Qso("K2BB"));
            Assert.Equal(["K1AA", "K2BB"], Calls(P("cut.adi")));
        }

        [Fact]
        public void ContactsWithNoTimeAreNotTakenForDuplicates()
        {
            var log = ContactLog.Open(P("log.adi"));
            var untimed = Qso("K1AA", "");
            untimed["NOTES"] = "first";
            log.Add(untimed);
            Assert.False(log.IsDuplicate(Qso("K1AA", "000000")));
            Assert.False(log.IsDuplicate(Qso("K1AA", "")));
        }

        [Fact]
        public void CsvCellsAreNotFormulas()
        {
            var r = Qso("K1AA");
            r["NAME"] = "=1+1";
            r["RST_SENT"] = "-05";
            ContactLog.ExportCsv(P("out.csv"), [r]);
            var text = File.ReadAllText(P("out.csv"));
            Assert.Contains(",'=1+1,", text);
            Assert.Contains(",-05,", text);
        }

        [Fact]
        public void ADamagedSettingsFileIsKept()
        {
            File.WriteAllText(P("ui.json"), "{ \"MyName\": \"Chr");
            var s = UiSettings.Load(P("ui.json"));
            Assert.Contains("ui.json.bad", s.LoadProblem);
            s.Save();
            Assert.Contains("Chr", File.ReadAllText(P("ui.json.bad")));
        }

        [Fact]
        public void ASaveThatFailsIsReportedAndThePortGivenIsNotKept()
        {
            SimpleDigi.Program.EnginePort = 12345;
            try
            {
                var s = UiSettings.Load(P("ui.json"));
                Assert.Equal(12345, s.EnginePort);
                s.Save();
                Assert.Equal(12345, s.EnginePort);
                Assert.DoesNotContain("12345", File.ReadAllText(P("ui.json")));
                string? said = null;
                s.SaveFailed += x => said = x;
                Directory.CreateDirectory(P("ui.json.tmp"));
                s.Save();
                Assert.NotNull(said);
            }
            finally { SimpleDigi.Program.EnginePort = null; }
        }

        [Fact]
        public void MacroFilesStayInTheirFolder()
        {
            Assert.NotNull(MacroFiles.Resolve(_dir, "brag.txt"));
            Assert.Null(MacroFiles.Resolve(_dir, "../engine.token"));
            Assert.Null(MacroFiles.Resolve(_dir, @"sub\..\..\engine.token"));
            Assert.Null(MacroFiles.Resolve(_dir, Path.GetFullPath(P("x"))));
            var plan = MacroExpander.Expand("<FILE:a>", new MacroContext { ReadFile = _ => "<FILE:a>" });
            Assert.Contains(plan.Warnings, w => w.Contains("too many"));
        }

        [Fact]
        public void AnAlertIsToldOnce()
        {
            var a = new TextAlerts { MyCall = "N0CALL" };
            a.SetPatterns("dx");
            Assert.Equal(2, a.Add("dx N0CALL ").Count);
            Assert.Empty(a.Add("k"));
        }

        [Fact]
        public async Task AnEngineThatDoesNotStartIsStopped()
        {
            if (OperatingSystem.IsWindows()) return;
            // A stand-in that never says it is listening, and notes being asked to end.
            var script = P("engine.sh");
            File.WriteAllText(script, $"#!/bin/sh\ntrap 'echo > \"{P("asked")}\"; exit 0' TERM\nwhile :; do sleep 0.1; done\n");
            File.SetUnixFileMode(script, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
            using var engine = new EngineProcess(script) { StartTimeout = TimeSpan.FromSeconds(1) };
            // a time-out, not a cancellation: the window goes on trying after it
            await Assert.ThrowsAsync<TimeoutException>(() => engine.StartAsync([], CancellationToken.None));
            Assert.True(engine.HasExited);
            Assert.True(File.Exists(P("asked")));
        }
    }
}
