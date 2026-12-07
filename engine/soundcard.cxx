// soundcard.cxx -- see soundcard.h
//
// Receive: the input is read in whatever it has ready (polled every 5 ms;
// no PortAudio callback, so nothing here runs on the audio system's own
// thread), its first channel corrected by engine.rxPpm and handed to the
// host at the card's rate. The host resamples to 8 kHz as for TCI audio.
//
// Transmit: the control thread keys the radio, waits engine.pttDelayMs,
// starts the output and keeps it filled from TxControl's ring with no more
// than the card will take without waiting, so that it never blocks in a
// write and looks at the lock, the abort flag and its watchdogs every few
// milliseconds. At the end the output plays out what it holds (an abort
// throws it away), and only then is PTT released. The play-out is watched
// here, not left to Pa_StopStream(), and has a deadline: a sound system that
// never finishes playing must not keep the radio keyed. PTT goes off before
// the output is stopped, so that it never waits for the sound system.
//
// PTT through rigctld: a PTT command rigctld does not answer makes the link
// go, but the radio may still be keyed. "T 0" is sent on the link before it
// is closed, and after that every new connection begins with a "T 0" that
// rigctld has to confirm; until it has, PTT is "lost", nothing is keyed and
// the emergency unkey stays armed.
//
// Test only (engine/tests/e2e.py): SIMPLEDIGI_TEST_SOUNDCARD="out=FILE.wav,
// stall=MS,endhang=1,in=FILE.wav" adds a device named "test" that takes
// audio at the rate a card would and writes it to FILE.wav (out), stops
// taking any MS after it starts (stall), stops playing once it is asked to
// play out the end of a transmission, as a sound system whose stop never
// returns (endhang), and plays a WAV file in a loop as its input (in;
// silence without it). Without the variable there is no such device.
#include "net.h"
#include "soundcard.h"
#include "host.h"
#include "events.h"
#include "tx.h"
#include "monitor.h"   // portaudio_lock()

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <portaudio.h>
#include <samplerate.h>
#include <sndfile.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <sys/ioctl.h>
#  include <termios.h>
#  include <unistd.h>
#endif

namespace {

using clk = std::chrono::steady_clock;

enum {
	RIG_POLL_MS = 500,       // VFO and mode read this often while not keyed
	RIG_RETRY_MS = 3000,     // a lost rigctld is tried again after this long
	RIG_REPLY_MS = 1000,     // rigctld has this long to answer a command
	PTT_REPLY_MS = 1000,     // ... and to confirm a PTT command
	PLAY_OUT_SLACK_MS = 500, // the end of a transmission: this long more than the card should need to play what it holds
	PLAY_OUT_MAX_MS = 3000,  // ... and never more than this
	OUT_BLOCK = 480,         // frames taken from the ring at a time (10 ms at 48 kHz)
	TEST_OUT_BUFFER_MS = 100 // what the test device holds before it plays
};

// ---- the emergency unkey (signal-safe) ---------------------------------
// The rigctld socket and the serial port of the open sound card, and
// whether this engine has keyed the radio through one of them.
std::atomic<long long> em_rig{-1};
std::atomic<long long> em_serial{-1};
std::atomic<int> em_line{0};          // 1 rts, 2 dtr
std::atomic<bool> em_keyed{false};

// ---- test device ---------------------------------------------------------
struct TestSpec { bool on = false; std::string out, in; int stall_ms = 0; bool endhang = false; };
const TestSpec &test_spec()
{
	static TestSpec t = [] {
		TestSpec s;
		const char *v = getenv("SIMPLEDIGI_TEST_SOUNDCARD");
		if (!v) return s;
		s.on = true;
		std::string all = v;
		size_t p = 0;
		while (p <= all.size()) {
			size_t c = all.find(',', p);
			std::string kv = all.substr(p, c == std::string::npos ? std::string::npos : c - p);
			size_t eq = kv.find('=');
			if (eq != std::string::npos) {
				std::string k = kv.substr(0, eq), val = kv.substr(eq + 1);
				if (k == "out") s.out = val;
				else if (k == "in") s.in = val;
				else if (k == "stall") s.stall_ms = atoi(val.c_str());
				else if (k == "endhang") s.endhang = atoi(val.c_str()) != 0;
			}
			if (c == std::string::npos) break;
			p = c + 1;
		}
		return s;
	}();
	return t;
}

std::string lower(std::string s) { for (char &c : s) c = (char)tolower((unsigned char)c); return s; }
std::string upper(std::string s) { for (char &c : s) c = (char)toupper((unsigned char)c); return s; }

// hamlib's mode names, from TCI's (digu, ...) or as given.
std::string hamlib_mode(const std::string &m)
{
	const std::string s = lower(m);
	if (s == "digu" || s == "pktusb" || s == "usb-d" || s == "data-u") return "PKTUSB";
	if (s == "digl" || s == "pktlsb" || s == "lsb-d" || s == "data-l") return "PKTLSB";
	if (s == "cwu") return "CW";
	if (s == "cwl") return "CWR";
	return upper(m);
}
// Below the dial: the audio offset counts down from the VFO.
bool hamlib_lsb(const std::string &m)
{
	const std::string s = upper(m);
	return s == "LSB" || s == "PKTLSB" || s == "CWR" || s == "RTTY" || s == "ECSSLSB";
}

std::string pa_text(PaError e) { return Pa_GetErrorText(e); }

} // namespace

void soundcard_emergency_unkey()
{
	if (!em_keyed.load()) return;
	const long long r = em_rig.load();
	if (r >= 0) {
		static const char off[] = "T 0\n";
#ifdef _WIN32
		::send((SOCKET)r, off, (int)sizeof off - 1, 0);
#else
		ssize_t w = ::send((int)r, off, sizeof off - 1, 0);
		(void)w;
#endif
	}
	const long long s = em_serial.load();
	if (s >= 0) {
#ifdef _WIN32
		EscapeCommFunction((HANDLE)(intptr_t)s, em_line.load() == 1 ? CLRRTS : CLRDTR);
#else
		int bits = em_line.load() == 1 ? TIOCM_RTS : TIOCM_DTR;
		ioctl((int)s, TIOCMBIC, &bits);
#endif
	}
	em_keyed = false;
}

// ---- the devices ---------------------------------------------------------
struct SoundCard::Dev {
	bool pa = false;             // Pa_Initialize done
	PaStream *in = 0, *out = 0;
	int in_ch = 1, out_ch = 1;
	double in_rate = 48000, out_rate = 48000;
	std::string in_name, out_name;
	bool test_in = false, test_out = false;
	// test input: a recording played in a loop (empty: silence)
	std::vector<float> tin;
	size_t tin_pos = 0;
	clk::time_point tin_t0;
	unsigned long long tin_given = 0;
	// test output: frames written and when it was started
	SNDFILE *trec = 0;
	bool tout_running = false;
	clk::time_point tout_t0;
	unsigned long long tout_written = 0;
	long long tout_frozen = -1;   // endhang: frames played when it stopped playing; -1 playing
	long out_cap = 0;             // the most frames the output was ever ready to take: its buffer, empty
	// serial PTT
#ifdef _WIN32
	HANDLE serial = INVALID_HANDLE_VALUE;
#else
	int serial = -1;
#endif
	int line = 0;                // 1 rts, 2 dtr

	~Dev()
	{
		if (in) Pa_AbortStream(in);     // its own streams: no lock (a device that hangs here holds up no one else)
		if (out) Pa_AbortStream(out);
		std::lock_guard<std::recursive_mutex> pl(portaudio_lock());
		if (in) Pa_CloseStream(in);
		if (out) Pa_CloseStream(out);
		if (pa) Pa_Terminate();
		if (trec) sf_close(trec);
		close_serial();
	}

	// ---- output, for the control thread -----------------------------
	bool out_start(std::string &err)
	{
		if (test_out) { tout_running = true; tout_t0 = clk::now(); tout_written = 0; return true; }
		PaError e = Pa_StartStream(out);
		if (e != paNoError) { err = pa_text(e); return false; }
		const signed long n = Pa_GetStreamWriteAvailable(out);
		out_cap = n > 0 ? (long)n : 0;
		return true;
	}
	// The end of a transmission: the last audio has been written and is to
	// be played. (The test device with endhang stops playing here.)
	void out_play_out_begin()
	{
		if (test_out && test_spec().endhang && tout_running) tout_frozen = test_played();
	}
	// Frames written and not yet played; 0 also when that cannot be known.
	long long out_held()
	{
		if (test_out) return tout_running ? (long long)tout_written - test_played() : 0;
		const long w = out_writable();
		return w < 0 || w >= out_cap ? 0 : out_cap - w;
	}
	// What the card holds beyond its buffer (the system's own), in seconds.
	double out_latency_s()
	{
		if (test_out) return 0;
		const PaStreamInfo *i = Pa_GetStreamInfo(out);
		const double l = i ? i->outputLatency : 0;
		return l > 0 && l < 0.5 ? l : l >= 0.5 ? 0.5 : 0;
	}
	// Stops the output at once; what it still holds is not played.
	void out_halt()
	{
		if (test_out) { tout_running = false; tout_frozen = -1; return; }
		if (Pa_IsStreamStopped(out) == 0) Pa_AbortStream(out);
	}
	long long test_played() const
	{
		const TestSpec &ts = test_spec();
		if (tout_frozen >= 0) return tout_frozen;
		double ms = std::chrono::duration<double, std::milli>(clk::now() - tout_t0).count();
		if (ts.stall_ms > 0 && ms > ts.stall_ms) ms = ts.stall_ms;
		long long p = (long long)(ms * out_rate / 1000.0);
		return p < (long long)tout_written ? p : (long long)tout_written;
	}
	// Frames the output takes now without waiting; -1 on an error.
	long out_writable()
	{
		if (test_out) {
			const long long cap = (long long)(out_rate * TEST_OUT_BUFFER_MS / 1000);
			const long long held = (long long)tout_written - test_played();
			return (long)(cap - held > 0 ? cap - held : 0);
		}
		signed long n = Pa_GetStreamWriteAvailable(out);
		if (n > out_cap) out_cap = (long)n;
		return n < 0 ? -1 : (long)n;
	}
	bool out_write(const float *mono, long n, std::string &err)
	{
		if (test_out) {
			if (trec) sf_writef_float(trec, mono, n);
			tout_written += (unsigned long long)n;
			return true;
		}
		std::vector<float> buf((size_t)n * (size_t)out_ch);
		for (long i = 0; i < n; i++)
			for (int c = 0; c < out_ch; c++) buf[(size_t)i * out_ch + c] = mono[i];   // the same on every channel
		PaError e = Pa_WriteStream(out, buf.data(), (unsigned long)n);
		if (e != paNoError && e != paOutputUnderflowed) { err = pa_text(e); return false; }
		return true;
	}

	// ---- input, for the receive thread ---------------------------------
	// Up to cap frames of the first channel; 0: nothing yet; -1: an error.
	long in_read(float *mono, long cap, std::string &err)
	{
		if (test_in) {
			const double due = std::chrono::duration<double>(clk::now() - tin_t0).count() * in_rate;
			long n = (long)(due - (double)tin_given);
			if (n <= 0) return 0;
			if (n > cap) n = cap;
			for (long i = 0; i < n; i++) {
				mono[i] = tin.empty() ? 0.f : tin[tin_pos];
				if (!tin.empty() && ++tin_pos >= tin.size()) tin_pos = 0;
			}
			tin_given += (unsigned long long)n;
			return n;
		}
		signed long avail = Pa_GetStreamReadAvailable(in);
		if (avail < 0) { err = pa_text((PaError)avail); return -1; }
		if (avail == 0) return 0;
		long n = avail < cap ? (long)avail : cap;
		std::vector<float> buf((size_t)n * (size_t)in_ch);
		PaError e = Pa_ReadStream(in, buf.data(), (unsigned long)n);
		if (e != paNoError && e != paInputOverflowed) { err = pa_text(e); return -1; }
		for (long i = 0; i < n; i++) mono[i] = buf[(size_t)i * in_ch];
		return n;
	}

	// ---- serial PTT ----------------------------------------------------
	bool open_serial(const std::string &port, int which, std::string &err)
	{
		line = which;
#ifdef _WIN32
		std::string path = port.rfind("\\\\.\\", 0) == 0 ? port : "\\\\.\\" + port;
		serial = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
		if (serial == INVALID_HANDLE_VALUE) { err = "cannot open " + port; return false; }
		EscapeCommFunction(serial, CLRRTS);   // both lines down: an interface may key on either
		EscapeCommFunction(serial, CLRDTR);
		em_serial = (long long)(intptr_t)serial;
#else
		serial = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
		if (serial < 0) { err = "cannot open " + port + ": " + strerror(errno); return false; }
		int bits = TIOCM_RTS | TIOCM_DTR;
		if (ioctl(serial, TIOCMBIC, &bits) != 0) {   // opening a port may raise RTS and DTR: both down at once (an interface may key on either)
			err = port + " is not a serial port with RTS and DTR lines";
			::close(serial); serial = -1;
			return false;
		}
		em_serial = serial;
#endif
		em_line = line;
		return true;
	}
	bool serial_set(bool on)
	{
#ifdef _WIN32
		if (serial == INVALID_HANDLE_VALUE) return false;
		return EscapeCommFunction(serial, line == 1 ? (on ? SETRTS : CLRRTS) : (on ? SETDTR : CLRDTR)) != 0;
#else
		if (serial < 0) return false;
		int bits = line == 1 ? TIOCM_RTS : TIOCM_DTR;
		return ioctl(serial, on ? TIOCMBIS : TIOCMBIC, &bits) == 0;
#endif
	}
	void close_serial()
	{
#ifdef _WIN32
		if (serial != INVALID_HANDLE_VALUE) { serial_set(false); em_serial = -1; CloseHandle(serial); serial = INVALID_HANDLE_VALUE; }
#else
		if (serial >= 0) { serial_set(false); em_serial = -1; ::close(serial); serial = -1; }
#endif
	}
};

namespace {

// A device of the given direction by name; empty: the default. -1 when not found.
PaDeviceIndex find_device(const std::string &name, bool input)
{
	if (name.empty()) return input ? Pa_GetDefaultInputDevice() : Pa_GetDefaultOutputDevice();
	const PaHostApiIndex def_api = Pa_GetDefaultHostApi();
	PaDeviceIndex other = paNoDevice;
	for (PaDeviceIndex i = 0; i < Pa_GetDeviceCount(); i++) {
		const PaDeviceInfo *di = Pa_GetDeviceInfo(i);
		if (!di || (input ? di->maxInputChannels : di->maxOutputChannels) < 1) continue;
		if (name != di->name) continue;
		if (di->hostApi == def_api) return i;   // the system's usual API where a device has several
		if (other == paNoDevice) other = i;
	}
	return other;
}

// 48 kHz, else 44.1 kHz, else what the device prefers.
double pick_rate(const PaStreamParameters *in, const PaStreamParameters *out, double preferred)
{
	for (double r : { 48000.0, 44100.0 })
		if (Pa_IsFormatSupported(in, out, r) == paFormatIsSupported) return r;
	return preferred;
}

} // namespace

bool SoundCard::devices(Json &out, std::string &err)
{
	out = Json::array();
	std::lock_guard<std::recursive_mutex> pl(portaudio_lock());
	PaError e = Pa_Initialize();   // counted: harmless while a card is open
	// A computer with no sound system (a build machine) still has the test device.
	if (e != paNoError && !test_spec().on) { err = pa_text(e); return false; }
	const bool pa = e == paNoError;
	const PaDeviceIndex di_in = Pa_GetDefaultInputDevice(), di_out = Pa_GetDefaultOutputDevice();
	for (PaDeviceIndex i = 0; pa && i < Pa_GetDeviceCount(); i++) {
		const PaDeviceInfo *di = Pa_GetDeviceInfo(i);
		if (!di) continue;
		const PaHostApiInfo *ai = Pa_GetHostApiInfo(di->hostApi);
		Json d = Json::object();
		d["name"] = std::string(di->name);
		d["input"] = di->maxInputChannels > 0;
		d["output"] = di->maxOutputChannels > 0;
		d["defaultInput"] = i == di_in;
		d["defaultOutput"] = i == di_out;
		d["api"] = std::string(ai ? ai->name : "");
		out.push(d);
	}
	if (pa) Pa_Terminate();
	if (test_spec().on) {
		Json d = Json::object();
		d["name"] = "test"; d["input"] = true; d["output"] = true;
		d["defaultInput"] = false; d["defaultOutput"] = false; d["api"] = "test";
		out.push(d);
	}
	return true;
}

SoundCard::SoundCard(Host &h, EventQueue &e) : host(h), events(e) {}
SoundCard::~SoundCard() { close(); }

bool SoundCard::open(const Config &c, std::string &code, std::string &message)
{
	close();
	cfg = c;
	rx_ppm = c.rx_ppm; tx_ppm = c.tx_ppm;
	Dev *d = new Dev;
	auto fail = [&](const char *cd, const std::string &m) { code = cd; message = m; delete d; return false; };
	const TestSpec &ts = test_spec();
	d->test_in = ts.on && c.input == "test";
	d->test_out = ts.on && c.output == "test";
	std::unique_lock<std::recursive_mutex> pl(portaudio_lock());
	if (!d->test_in || !d->test_out) {
		PaError e = Pa_Initialize();
		if (e != paNoError) return fail("failed", "the sound system did not start: " + pa_text(e));
		d->pa = true;
	}
	// Input.
	if (d->test_in) {
		d->in_name = "test";
		d->in_rate = 48000;
		if (!ts.in.empty()) {
			SF_INFO si; memset(&si, 0, sizeof si);
			SNDFILE *f = sf_open(ts.in.c_str(), SFM_READ, &si);
			if (f) {
				std::vector<float> all((size_t)si.frames * (size_t)si.channels);
				sf_readf_float(f, all.data(), si.frames);
				sf_close(f);
				for (sf_count_t i = 0; i < si.frames; i++) d->tin.push_back(all[(size_t)i * si.channels]);
				d->in_rate = si.samplerate;
			}
		}
		d->tin_t0 = clk::now();
	} else {
		const PaDeviceIndex di = find_device(c.input, true);
		if (di == paNoDevice) return fail("not_found", c.input.empty() ? "this computer has no sound input" : "no sound input named \"" + c.input + "\" (audio.devices lists them)");
		const PaDeviceInfo *inf = Pa_GetDeviceInfo(di);
		d->in_name = inf->name;
		PaStreamParameters p; memset(&p, 0, sizeof p);
		p.device = di;
		p.channelCount = d->in_ch = inf->maxInputChannels >= 2 ? 2 : 1;
		p.sampleFormat = paFloat32;
		p.suggestedLatency = inf->defaultHighInputLatency;
		d->in_rate = pick_rate(&p, 0, inf->defaultSampleRate);
		PaError e = Pa_OpenStream(&d->in, &p, 0, d->in_rate, paFramesPerBufferUnspecified, paNoFlag, 0, 0);
		if (e != paNoError) { d->in = 0; return fail("failed", "cannot open the sound input \"" + d->in_name + "\": " + pa_text(e)); }
	}
	// Output.
	if (d->test_out) {
		d->out_name = "test";
		d->out_rate = 48000;
		if (!ts.out.empty()) {
			SF_INFO si; memset(&si, 0, sizeof si);
			si.samplerate = 48000; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
			d->trec = sf_open(ts.out.c_str(), SFM_WRITE, &si);
			if (d->trec) sf_command(d->trec, SFC_SET_UPDATE_HEADER_AUTO, 0, SF_TRUE);   // readable while it is written
		}
	} else {
		const PaDeviceIndex di = find_device(c.output, false);
		if (di == paNoDevice) return fail("not_found", c.output.empty() ? "this computer has no sound output" : "no sound output named \"" + c.output + "\" (audio.devices lists them)");
		const PaDeviceInfo *inf = Pa_GetDeviceInfo(di);
		d->out_name = inf->name;
		PaStreamParameters p; memset(&p, 0, sizeof p);
		p.device = di;
		p.channelCount = d->out_ch = inf->maxOutputChannels >= 2 ? 2 : 1;
		p.sampleFormat = paFloat32;
		p.suggestedLatency = inf->defaultHighOutputLatency;
		d->out_rate = pick_rate(0, &p, inf->defaultSampleRate);
		PaError e = Pa_OpenStream(&d->out, 0, &p, d->out_rate, paFramesPerBufferUnspecified, paNoFlag, 0, 0);
		if (e != paNoError) { d->out = 0; return fail("failed", "cannot open the sound output \"" + d->out_name + "\": " + pa_text(e)); }
	}
	// PTT on a serial line.
	if (c.ptt == "rts" || c.ptt == "dtr") {
		if (c.ptt_port.empty()) return fail("bad_request", "PTT on " + upper(c.ptt) + " needs the serial port (engine.pttPort)");
		std::string err;
		if (!d->open_serial(c.ptt_port, c.ptt == "rts" ? 1 : 2, err)) return fail("failed", "PTT: " + err);
	}
	if (!d->test_in) {
		PaError e = Pa_StartStream(d->in);
		if (e != paNoError) return fail("failed", "cannot start the sound input \"" + d->in_name + "\": " + pa_text(e));
	}
	pl.unlock();
	dev = d;
	quit = false;
	{ std::lock_guard<std::mutex> l(req_m); requests.clear(); }
	source = host.audio_begin();
	host.tx.radio_rate = (int)dev->out_rate;
	host.audio_status("soundcard", "running", "in: " + dev->in_name + ", out: " + dev->out_name, (int)dev->in_rate);
	rx_thread = std::thread([this] { rx_run(); });
	ctl_thread = std::thread([this] { ctl_run(); });
	return true;
}

void SoundCard::close()
{
	if (!ctl_thread.joinable() && !rx_thread.joinable() && !dev) return;
	quit = true;
	if (ctl_thread.joinable()) ctl_thread.join();   // unkeys on its way out
	if (rx_thread.joinable()) rx_thread.join();
	delete dev;
	dev = 0;
	host.audio_status("soundcard", "closed", "", 0);
}

bool SoundCard::set_rig(unsigned long long hz, const std::string &modulation, std::string &message)
{
	if (!is_open()) { message = "no sound card is open"; return false; }
	if (!cfg.rigctld && cfg.ptt != "rigctld") { message = "no rig control: set engine.rigControl to rigctld (hamlib's rigctld must run)"; return false; }
	if (!modulation.empty()) {
		for (char ch : modulation) if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_') { message = "modulation: letters, digits, - and _"; return false; }
	}
	std::lock_guard<std::mutex> l(req_m);
	if (requests.size() >= 16) { message = "too many rig commands waiting"; return false; }
	requests.push_back(Request{ hz, modulation });
	return true;
}

// ---- receive thread --------------------------------------------------------
void SoundCard::rx_run()
{
	std::vector<float> buf(4800), out;
	SRC_STATE *src = 0;
	int ppm_now = 0;
	std::string err;
	while (!quit) {
		long n = dev->in_read(buf.data(), (long)buf.size(), err);
		if (n < 0) {
			host.audio_status("soundcard", "error", "the sound input \"" + dev->in_name + "\" stopped: " + err, 0);
			break;
		}
		if (n == 0) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); continue; }
		const int ppm = rx_ppm;
		const float *s = buf.data();
		long m = n;
		if (ppm != 0) {
			// The card runs at in_rate * (1 + ppm/1e6): to the rate it claims.
			const double ratio = 1.0 / (1.0 + ppm / 1e6);
			if (!src || ppm != ppm_now) {
				if (src) src_delete(src);
				int e = 0;
				src = src_new(SRC_SINC_FASTEST, 1, &e);
				ppm_now = ppm;
			}
			if (src) {
				out.resize((size_t)n + 64);
				SRC_DATA sd; memset(&sd, 0, sizeof sd);
				sd.data_in = buf.data(); sd.input_frames = n;
				sd.data_out = out.data(); sd.output_frames = (long)out.size();
				sd.src_ratio = ratio;
				if (src_process(src, &sd) == 0) { s = out.data(); m = sd.output_frames_gen; }
			}
		}
		if (m > 0) host.push_audio(source, s, (size_t)m, (int)dev->in_rate, false, now_ms() - 1000.0 * m / dev->in_rate);
	}
	if (src) src_delete(src);
}

// ---- control thread: rigctld, PTT, transmit audio ---------------------------
struct SoundCard::Ctl {
	SoundCard &c;
	Dev &d;
	TxControl &t;
	explicit Ctl(SoundCard &sc) : c(sc), d(*sc.dev), t(sc.host.tx) {}

	unsigned gen = 0;                 // this radio session (TxControl::radio_ready); 0: not ready
	bool keyed = false;               // PTT is on (or VOX: the output runs) for keyed_id
	// rigctld PTT: an unkey rigctld did not confirm. The radio may still be
	// keyed: "T 0" first on every connection until rigctld confirms it, and
	// no radio session (nothing keyed) meanwhile.
	bool unkey_pending = false;
	clk::time_point unkey_retry;
	bool playing = false;             // the output has been started
	unsigned keyed_id = 0;
	clk::time_point keyed_at, play_at, progress;
	std::vector<float> pending;       // corrected audio not yet taken by the card
	SRC_STATE *txsrc = 0;
	int txsrc_ppm = 0;
	std::string warning;              // for the rig event

	// rigctld
	sock_t rig = SOCK_NONE;
	std::string rbuf;
	clk::time_point rig_next_try, rig_next_poll;
	unsigned long long freq = 0;
	std::string mode;
	bool rig_reported = false;

	~Ctl() { if (txsrc) src_delete(txsrc); rig_close(); }

	bool needs_rig() const { return c.cfg.ptt == "rigctld" || c.cfg.rigctld; }

	// ---- rigctld ----------------------------------------------------------
	void rig_close()
	{
		if (rig != SOCK_NONE) { em_rig = -1; net::close(rig); rig = SOCK_NONE; }
		rbuf.clear();
	}
	void rig_lost(const std::string &why)
	{
		if (rig == SOCK_NONE) return;
		fprintf(stderr, "simpledigi-engine: rigctld at %s:%d: %s\n", c.cfg.rig_host.c_str(), c.cfg.rig_port, why.c_str());
		if (c.cfg.ptt == "rigctld") {
			// The radio may be keyed: one more "T 0" on the link before it goes
			// (rigctld may yet act on it), and the radio session ends here, so
			// that no start is accepted until a new link has confirmed PTT off.
			if (keyed || unkey_pending || em_keyed) {
				static const char off[] = "T 0\n";
				net::send_all(rig, off, sizeof off - 1, 100);
			}
			if (gen != 0) { gen = 0; t.radio_lost(); }
		}
		rig_close();
		warning = "rigctld: " + why;
		rig_next_try = clk::now() + std::chrono::milliseconds(RIG_RETRY_MS);
		push_rig();
	}
	// One line of rigctld's answer; false on a time-out or a closed link.
	bool rig_line(std::string &line, int timeout_ms)
	{
		const auto until = clk::now() + std::chrono::milliseconds(timeout_ms);
		for (;;) {
			size_t nl = rbuf.find('\n');
			if (nl != std::string::npos) {
				line = rbuf.substr(0, nl);
				if (!line.empty() && line.back() == '\r') line.pop_back();
				rbuf.erase(0, nl + 1);
				return true;
			}
			const int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(until - clk::now()).count();
			if (left <= 0) return false;
			if (!net::wait_readable(rig, left)) continue;
			char b[512];
			int n = net::recv_some(rig, b, sizeof b);
			if (n == 0 || n == -1) return false;
			if (n > 0) rbuf.append(b, (size_t)n);
		}
	}
	// Sends cmd and reads its answer: want lines, or one "RPRT n" line.
	// False (and the link dropped) when rigctld does not answer.
	bool rig_ask(const std::string &cmd, std::vector<std::string> &lines, int want, int timeout_ms)
	{
		lines.clear();
		if (rig == SOCK_NONE) return false;
		rbuf.clear();
		if (!net::send_all(rig, cmd.data(), cmd.size(), 500)) { rig_lost("does not take commands"); return false; }
		for (int i = 0; i < want; i++) {
			std::string l;
			if (!rig_line(l, timeout_ms)) { rig_lost("did not answer \"" + cmd.substr(0, cmd.size() - 1) + "\""); return false; }
			lines.push_back(l);
			if (l.rfind("RPRT", 0) == 0) break;
		}
		return true;
	}
	static int rprt(const std::vector<std::string> &lines)   // the RPRT code; 1 when there is none
	{
		if (lines.empty() || lines[0].rfind("RPRT", 0) != 0) return 1;
		return atoi(lines[0].c_str() + 4);
	}
	void rig_service(clk::time_point now)
	{
		if (!needs_rig()) return;
		if (rig == SOCK_NONE) {
			if (keyed) return;   // a connect can hold this thread up for a second: never while keyed
			if (now < rig_next_try) return;
			std::string err;
			rig = net::connect_tcp(c.cfg.rig_host, c.cfg.rig_port, 1000, err);
			if (rig == SOCK_NONE) {
				rig_next_try = now + std::chrono::milliseconds(RIG_RETRY_MS);
				std::string w = "rigctld at " + c.cfg.rig_host + ":" + std::to_string(c.cfg.rig_port) + " is not answering (" + err + "); start it, or choose another PTT";
				if (w != warning) { warning = w; push_rig(); }
				return;
			}
			em_rig = (long long)rig;
			warning.clear();
			rig_next_poll = now;
			fprintf(stderr, "simpledigi-engine: rigctld at %s:%d connected\n", c.cfg.rig_host.c_str(), c.cfg.rig_port);
		}
		if (keyed) return;   // nothing but PTT while keyed
		// PTT off not confirmed: before anything else, until rigctld confirms it.
		if (unkey_pending) {
			if (now < unkey_retry) return;
			confirm_unkey();
			if (unkey_pending) { unkey_retry = now + std::chrono::milliseconds(RIG_RETRY_MS); return; }
		}
		// Rig commands from other threads, only while nothing is starting or running.
		if (t.state == TxControl::RX) {
			std::deque<Request> todo;
			{ std::lock_guard<std::mutex> l(c.req_m); todo.swap(c.requests); }
			for (const Request &r : todo) {
				std::vector<std::string> lines;
				char b[128];
				if (r.hz) {
					snprintf(b, sizeof b, "F %llu\n", r.hz);
					if (!rig_ask(b, lines, 1, RIG_REPLY_MS)) return;
					if (rprt(lines) != 0) warning = "rigctld refused the frequency (" + (lines.empty() ? std::string() : lines[0]) + ")";
				}
				if (!r.mode.empty()) {
					snprintf(b, sizeof b, "M %s 0\n", hamlib_mode(r.mode).c_str());
					if (!rig_ask(b, lines, 1, RIG_REPLY_MS)) return;
					if (rprt(lines) != 0) warning = "rigctld refused the mode " + hamlib_mode(r.mode) + " (" + (lines.empty() ? std::string() : lines[0]) + ")";
				}
				rig_next_poll = now;
			}
		}
		if (now < rig_next_poll) return;
		rig_next_poll = now + std::chrono::milliseconds(RIG_POLL_MS);
		std::vector<std::string> lines;
		if (!rig_ask("f\n", lines, 1, RIG_REPLY_MS)) return;
		unsigned long long f = lines.empty() || rprt(lines) != 1 ? 0 : strtoull(lines[0].c_str(), 0, 10);
		if (!rig_ask("m\n", lines, 2, RIG_REPLY_MS)) return;
		std::string m = lines.empty() || rprt(lines) != 1 ? "" : lines[0];
		if (f != freq || m != mode || !rig_reported) { freq = f; mode = m; push_rig(); }
	}
	// The rig event and the host's dial, as the TCI client gives them.
	void push_rig()
	{
		if (!needs_rig()) return;
		const bool connected = rig != SOCK_NONE;
		Json j = Json::object();
		j["connected"] = connected;
		j["protocol"] = "rigctld";
		j["device"] = c.cfg.rig_host + ":" + std::to_string(c.cfg.rig_port);
		j["frequencyHz"] = (double)freq;
		j["modulation"] = mode;
		j["sideband"] = hamlib_lsb(mode) ? "lsb" : "usb";
		j["filterLoHz"] = 0;
		j["filterHiHz"] = 0;
		j["transmitting"] = keyed;
		if (!warning.empty()) j["rigWarning"] = warning;
		c.events.push(Event::state("rig", j));
		rig_reported = true;
		Host::RigInfo ri;
		ri.vfo_hz = connected ? freq : 0;
		ri.usb = !hamlib_lsb(mode);
		Host *h = &c.host;
		h->post([h, ri] { h->set_rig(ri); });
	}

	// "T 0" on the link there is now, for an unkey rigctld did not confirm.
	void confirm_unkey()
	{
		std::vector<std::string> lines;
		if (!rig_ask("T 0\n", lines, 1, PTT_REPLY_MS)) return;   // the link went again
		if (rprt(lines) != 0) {
			warning = "rigctld refused PTT off (" + (lines.empty() ? std::string() : lines[0]) + "): the radio may still be transmitting";
			fprintf(stderr, "simpledigi-engine: %s\n", warning.c_str());
			push_rig();
			return;
		}
		fprintf(stderr, "simpledigi-engine: rigctld confirmed PTT off\n");
		unkey_pending = false;
		em_keyed = false;
		warning.clear();
		if (gen == 0) gen = t.radio_ready();   // before "off" is told: a client that starts at once finds the radio there
		t.set_ptt(TxControl::PTT_OFF);
		push_rig();
	}

	// ---- PTT ----------------------------------------------------------------
	bool ptt(bool on, std::string &err)
	{
		const std::string &how = c.cfg.ptt;
		if (how == "rts" || how == "dtr") {
			if (!d.serial_set(on)) { err = "the serial line could not be set"; return false; }
			return true;
		}
		if (how == "rigctld") {
			std::vector<std::string> lines;
			if (!rig_ask(on ? "T 1\n" : "T 0\n", lines, 1, PTT_REPLY_MS)) { err = "rigctld did not answer"; return false; }
			if (rprt(lines) != 0) { err = "rigctld refused PTT (" + (lines.empty() ? std::string() : lines[0]) + ")"; return false; }
			return true;
		}
		return true;   // vox: the radio keys on the audio
	}

	bool may_transmit() const
	{
		return t.keyable() && !t.locked && !t.abort && gen != 0 && t.tx_radio_gen == gen && t.radio_gen == gen;
	}

	void key(unsigned id)
	{
		std::string err;
		em_keyed = true;   // from here a crash unkeys
		t.set_ptt(TxControl::PTT_KEY_SENT);
		if (!ptt(true, err)) {
			fprintf(stderr, "simpledigi-engine: PTT on: %s\n", err.c_str());
			t.abort_with("radio");
			std::string e2;
			if (ptt(false, e2)) {
				em_keyed = false;
				t.set_ptt(TxControl::PTT_OFF);
			} else {   // not known whether the radio keyed: as for an unkey that was not confirmed
				unkey_pending = c.cfg.ptt == "rigctld";
				t.set_ptt(TxControl::PTT_LOST);
			}
			return;
		}
		keyed = true;
		keyed_id = id;
		keyed_at = clk::now();
		playing = false;
		pending.clear();
		t.set_ptt(TxControl::PTT_ON);
		if (needs_rig()) push_rig();
	}

	// The end of a transmission: the card plays what it holds, watched from
	// here, for as long as it should take and a little more, never more than
	// PLAY_OUT_MAX_MS. An abort or the lock ends the wait at once.
	void play_out()
	{
		d.out_play_out_begin();
		const double lat = d.out_latency_s();
		const double need_ms = 1000.0 * ((double)d.out_held() / d.out_rate + lat) + PLAY_OUT_SLACK_MS;
		const auto start = clk::now();
		const auto until = start + std::chrono::milliseconds((long long)(need_ms < PLAY_OUT_MAX_MS ? need_ms : PLAY_OUT_MAX_MS));
		bool empty = false;
		clk::time_point empty_at;
		while (!t.abort && !t.locked) {
			const auto now = clk::now();
			if (!empty && d.out_held() <= 0) { empty = true; empty_at = now; }
			if (empty && now - empty_at >= std::chrono::duration<double>(lat)) return;   // the system's own buffer too
			if (now >= until) {
				fprintf(stderr, "simpledigi-engine: the sound card did not play out the end of the transmission in %d ms: PTT released\n",
					(int)std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
				return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
	}

	void unkey(bool want_play_out)
	{
		if (!keyed) return;
		if (playing && want_play_out && !t.abort && !t.locked) play_out();
		t.set_ptt(TxControl::PTT_UNKEY_SENT);
		std::string err;
		const bool ok = ptt(false, err);
		// The output is stopped after PTT off, so that PTT off never waits for
		// the sound system. (With VOX this is what unkeys.)
		if (playing) d.out_halt();
		playing = false;
		pending.clear();
		if (!ok) {
			// Not known whether the radio heard it. rigctld: "T 0" again on the
			// next link (rig_service). The emergency unkey stays armed for a
			// crash or a stop meanwhile; the radio's own time-out is the last guard.
			fprintf(stderr, "simpledigi-engine: PTT off: %s\n", err.c_str());
			unkey_pending = c.cfg.ptt == "rigctld";
		} else em_keyed = false;
		keyed = false;
		t.set_ptt(ok ? TxControl::PTT_OFF : TxControl::PTT_LOST);
		if (needs_rig()) push_rig();
	}

	// Corrected transmit audio for the card: n frames into pending.
	void fill(size_t n)
	{
		std::vector<float> block(OUT_BLOCK), out;
		int guard = 0;
		while (pending.size() < n && guard++ < 64) {
			t.take_audio(block.data(), block.size(), 20);
			const int ppm = c.tx_ppm;
			if (ppm == 0) { pending.insert(pending.end(), block.begin(), block.end()); continue; }
			if (!txsrc || ppm != txsrc_ppm) {
				if (txsrc) src_delete(txsrc);
				int e = 0;
				txsrc = src_new(SRC_SINC_FASTEST, 1, &e);
				txsrc_ppm = ppm;
				if (!txsrc) { pending.insert(pending.end(), block.begin(), block.end()); continue; }
			}
			out.resize(block.size() * 2 + 64);
			SRC_DATA sd; memset(&sd, 0, sizeof sd);
			sd.data_in = block.data(); sd.input_frames = (long)block.size();
			sd.data_out = out.data(); sd.output_frames = (long)out.size();
			sd.src_ratio = 1.0 + ppm / 1e6;   // as fldigi: the card plays at its rate * (1 + ppm/1e6)
			if (src_process(txsrc, &sd) != 0) { pending.insert(pending.end(), block.begin(), block.end()); continue; }
			pending.insert(pending.end(), out.begin(), out.begin() + sd.output_frames_gen);
		}
	}

	// One turn: follow the transmit state, keep the output fed, talk to rigctld.
	void service()
	{
		const auto now = clk::now();
		const unsigned id = t.tx_id;
		// The radio session: the output is open; for rigctld PTT, rigctld answers
		// and has confirmed the last unkey.
		const bool ready = c.cfg.ptt != "rigctld" || (rig != SOCK_NONE && !unkey_pending);
		if (ready && gen == 0) gen = t.radio_ready();
		else if (!ready && gen != 0) { gen = 0; t.radio_lost(); }
		const bool want = may_transmit();
		// 1. Unkey first, also for a transmission that is not the one keyed for.
		if (keyed && (!want || t.tx_id != keyed_id)) unkey(true);
		if (keyed) {
			// 2. rigctld gone while keyed (nothing is sent to it then, so
			// only its closing the link says so): stop the audio at once.
			if (c.cfg.ptt == "rigctld" && rig != SOCK_NONE && net::wait_readable(rig, 0)) {
				char b[256];
				const int n = net::recv_some(rig, b, sizeof b);
				if (n == 0 || n == -1) {
					fprintf(stderr, "simpledigi-engine: rigctld closed the link while keyed: transmission stopped\n");
					t.abort_with("radio");
					rig_lost("closed the link while keyed; the radio may still be transmitting");
					unkey(false);
					return;
				}
				if (n > 0) rbuf.append(b, (size_t)n);
			}
			// Watchdogs, on this thread's own clock.
			if (std::chrono::duration<double>(now - keyed_at).count() > t.limit_s + TxControl::WATCHDOG_GRACE_S) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: keyed for %.0f s, limit %d s: unkeyed\n",
					std::chrono::duration<double>(now - keyed_at).count(), t.limit_s.load());
				t.abort_with("timeout");
				unkey(false);
				return;
			}
			// 3. PTT delay, then the output.
			if (!playing) {
				if (now - keyed_at < std::chrono::milliseconds(c.cfg.ptt_delay_ms)) return;
				std::string err;
				if (!d.out_start(err)) {
					fprintf(stderr, "simpledigi-engine: the sound output did not start: %s\n", err.c_str());
					t.abort_with("radio");
					unkey(false);
					return;
				}
				playing = true;
				play_at = progress = now;
			}
			// 4. Feed what the card takes without waiting.
			long room = d.out_writable();
			if (room < 0) {
				fprintf(stderr, "simpledigi-engine: the sound output failed: unkeyed\n");
				t.abort_with("radio");
				unkey(false);
				return;
			}
			if (room > 0) {
				fill((size_t)room);
				const long n = (long)pending.size() < room ? (long)pending.size() : room;
				std::string err;
				if (n > 0 && !d.out_write(pending.data(), n, err)) {
					fprintf(stderr, "simpledigi-engine: the sound output failed: %s: unkeyed\n", err.c_str());
					t.abort_with("radio");
					unkey(false);
					return;
				}
				pending.erase(pending.begin(), pending.begin() + n);
				progress = now;
			} else if (now - progress > std::chrono::milliseconds(TxControl::STALL_MS)) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: the sound card took no audio for %d ms: unkeyed\n", (int)TxControl::STALL_MS);
				t.abort_with("radio");
				unkey(false);
				return;
			}
		}
		// 5. rigctld: rig commands and the dial, never while keyed.
		rig_service(now);
		// 6. Key, for a transmission with audio waiting.
		if (!keyed && want && t.ready) {
			key(id);
			if (keyed && (!may_transmit() || t.tx_id != keyed_id)) unkey(false);
		}
	}
};

void SoundCard::ctl_run()
{
	Ctl s(*this);
	if (s.needs_rig()) s.push_rig();
	else { Host *h = &host; h->post([h] { h->set_rig(Host::RigInfo()); }); }
	while (!quit) {
		s.service();
		std::this_thread::sleep_for(std::chrono::milliseconds(s.keyed ? 2 : 10));
	}
	s.unkey(false);
	if (s.unkey_pending) {   // one more try on the way out, a connect included
		if (s.rig == SOCK_NONE) {
			std::string err;
			s.rig = net::connect_tcp(cfg.rig_host, cfg.rig_port, 1000, err);
			if (s.rig != SOCK_NONE) em_rig = (long long)s.rig;
		}
		if (s.rig != SOCK_NONE) s.confirm_unkey();
	}
	if (s.gen != 0) host.tx.radio_lost();
	if (s.needs_rig()) { s.rig_close(); s.push_rig(); }
	else { Host *h = &host; h->post([h] { h->set_rig(Host::RigInfo()); }); }
}
