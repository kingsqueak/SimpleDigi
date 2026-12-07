// monitor.cxx -- the audio monitor (monitor.h).
//
// The output thread keeps a small jitter buffer: it starts playing once
// PRIME_MS of receive audio is waiting, then takes 10 ms of it each time the
// card has room for 10 ms. When the audio runs out (a TCI stream's
// pause, the time a transmission takes) it plays silence and primes again,
// so the card is never starved into an error and the delay stays short.
#include "monitor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <portaudio.h>
#include <samplerate.h>
#include <sndfile.h>

namespace {

enum { PRIME_MS = 200, STEP = Monitor::IN_RATE / 100 };   // STEP: 10 ms of input

PaDeviceIndex find_output(const std::string &name)
{
	if (name.empty()) return Pa_GetDefaultOutputDevice();
	const PaHostApiIndex def_api = Pa_GetDefaultHostApi();
	PaDeviceIndex other = paNoDevice;
	for (PaDeviceIndex i = 0; i < Pa_GetDeviceCount(); i++) {
		const PaDeviceInfo *di = Pa_GetDeviceInfo(i);
		if (!di || di->maxOutputChannels < 1 || name != di->name) continue;
		if (di->hostApi == def_api) return i;   // the system's usual API where a device has several
		if (other == paNoDevice) other = i;
	}
	return other;
}

const char *test_file()
{
	const char *f = getenv("SIMPLEDIGI_TEST_MONITOR");
	return f && *f ? f : 0;
}

} // namespace

std::recursive_mutex &portaudio_lock()
{
	static std::recursive_mutex m;
	return m;
}

struct Monitor::Out {
	bool pa = false;
	PaStream *s = 0;
	int ch = 1;
	SNDFILE *test = 0;     // the test device
	~Out()
	{
		if (s) Pa_AbortStream(s);   // its own stream: no lock (a device that hangs here holds up no one else)
		std::lock_guard<std::recursive_mutex> pl(portaudio_lock());
		if (s) Pa_CloseStream(s);
		if (pa) Pa_Terminate();
		if (test) sf_close(test);
	}
};

Monitor::Monitor() {}
Monitor::~Monitor() { close(); }

void Monitor::set_level(double db)
{
	if (!(db >= -60)) db = -60;
	if (db > 0) db = 0;
	gain = pow(10.0, db / 20.0);
}

bool Monitor::configure(bool on, const std::string &device, double level_db, std::string &err)
{
	set_level(level_db);
	if (!on) { close(); return true; }
	if (running() && device == asked) return true;
	close();
	Out *o = new Out;
	auto fail = [&](const std::string &m) { err = m; delete o; return false; };
	const char *tf = test_file();
	if (tf && device == "test") {
		SF_INFO si; memset(&si, 0, sizeof si);
		si.samplerate = 48000; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
		o->test = sf_open(tf, SFM_WRITE, &si);
		if (!o->test) return fail(std::string("cannot write ") + tf);
		out_rate = 48000;
		dev_name = "test";
	} else {
		std::lock_guard<std::recursive_mutex> pl(portaudio_lock());
		PaError e = Pa_Initialize();
		if (e != paNoError) return fail(std::string("the sound system did not start: ") + Pa_GetErrorText(e));
		o->pa = true;
		const PaDeviceIndex di = find_output(device);
		if (di == paNoDevice) return fail(device.empty() ? "this computer has no sound output" : "no sound output named \"" + device + "\" (audio.devices lists them)");
		const PaDeviceInfo *inf = Pa_GetDeviceInfo(di);
		PaStreamParameters p; memset(&p, 0, sizeof p);
		p.device = di;
		p.channelCount = o->ch = inf->maxOutputChannels >= 2 ? 2 : 1;
		p.sampleFormat = paFloat32;
		p.suggestedLatency = inf->defaultHighOutputLatency;
		double rate = inf->defaultSampleRate;
		for (double r : { 48000.0, 44100.0 })
			if (Pa_IsFormatSupported(0, &p, r) == paFormatIsSupported) { rate = r; break; }
		e = Pa_OpenStream(&o->s, 0, &p, rate, paFramesPerBufferUnspecified, paNoFlag, 0, 0);
		if (e != paNoError) { o->s = 0; return fail("cannot open the sound output \"" + std::string(inf->name) + "\": " + Pa_GetErrorText(e)); }
		e = Pa_StartStream(o->s);
		if (e != paNoError) return fail("cannot start the sound output \"" + std::string(inf->name) + "\": " + Pa_GetErrorText(e));
		out_rate = (int)lround(rate);
		dev_name = inf->name;
	}
	asked = device;
	out = o;
	{
		std::lock_guard<std::mutex> l(m);
		held.clear();
		quit = false;
	}
	thread = std::thread([this] { run(); });
	return true;
}

void Monitor::close()
{
	if (thread.joinable()) {
		{ std::lock_guard<std::mutex> l(m); quit = true; }
		cv.notify_all();
		thread.join();
	}
	delete out;
	out = 0;
	dev_name.clear();
	asked.clear();
}

void Monitor::feed(const double *s, int n)
{
	if (!thread.joinable() || n <= 0) return;   // the modem thread is the only one that opens and closes it... or waits for close()
	{
		std::lock_guard<std::mutex> l(m);
		for (int i = 0; i < n; i++) held.push_back((float)s[i]);
		// Coming faster than it plays (a recording played fast) or the output
		// stuck: keep the newest, a short delay's worth.
		const size_t cap = (size_t)IN_RATE * MAX_HELD_MS / 1000, keep = (size_t)IN_RATE * PRIME_MS / 1000;
		if (held.size() > cap) held.erase(held.begin(), held.begin() + (long)(held.size() - keep));
	}
	cv.notify_one();
}

void Monitor::run()
{
	int e = 0;
	SRC_STATE *src = src_new(SRC_SINC_FASTEST, 1, &e);
	const double ratio = (double)out_rate / IN_RATE;
	std::vector<float> in, res, wide;
	bool priming = true;
	auto resample = [&](const float *x, long n) {
		res.resize((size_t)(n * ratio) + 64);
		SRC_DATA sd; memset(&sd, 0, sizeof sd);
		sd.data_in = x; sd.input_frames = n;
		sd.data_out = res.data(); sd.output_frames = (long)res.size();
		sd.src_ratio = ratio;
		if (!src || src_process(src, &sd) != 0) { res.clear(); return; }
		res.resize((size_t)sd.output_frames_gen);
		const float g = (float)gain.load();
		for (float &v : res) { v *= g; if (v > 1) v = 1; if (v < -1) v = -1; }
	};
	for (;;) {
		if (out->test) {
			// The test device: whatever comes, as it comes.
			{
				std::unique_lock<std::mutex> l(m);
				cv.wait_for(l, std::chrono::milliseconds(50), [this] { return quit || !held.empty(); });
				if (quit) break;
				in.assign(held.begin(), held.end());
				held.clear();
			}
			if (in.empty()) continue;
			resample(in.data(), (long)in.size());
			if (!res.empty()) sf_writef_float(out->test, res.data(), (sf_count_t)res.size());
			continue;
		}
		// A card: 10 ms at a time, as it has room.
		const long need = (long)(STEP * ratio) + 2;
		signed long room = Pa_GetStreamWriteAvailable(out->s);
		if (room < 0) {   // an error (the device went away): it will not come back by waiting
			fprintf(stderr, "simpledigi-engine: monitor: the sound output failed (%s): stopped\n", Pa_GetErrorText((PaError)room));
			break;
		}
		if (room < need) {
			std::unique_lock<std::mutex> l(m);
			cv.wait_for(l, std::chrono::milliseconds(5), [this] { return quit; });
			if (quit) break;
			continue;
		}
		in.assign((size_t)STEP, 0.0f);
		{
			std::lock_guard<std::mutex> l(m);
			if (quit) break;
			if (priming && held.size() >= (size_t)IN_RATE * PRIME_MS / 1000) priming = false;
			if (!priming) {
				if (held.size() < (size_t)STEP) priming = true;   // ran out: silence until enough waits again
				else {
					std::copy(held.begin(), held.begin() + STEP, in.begin());
					held.erase(held.begin(), held.begin() + STEP);
				}
			}
		}
		resample(in.data(), STEP);
		if (res.empty()) continue;
		wide.resize(res.size() * (size_t)out->ch);
		for (size_t i = 0; i < res.size(); i++)
			for (int c = 0; c < out->ch; c++) wide[i * (size_t)out->ch + (size_t)c] = res[i];
		Pa_WriteStream(out->s, wide.data(), (unsigned long)res.size());   // has room: does not wait
	}
	if (src) src_delete(src);
}
