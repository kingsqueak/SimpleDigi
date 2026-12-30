// host.h -- the modem host: owns the modem, the receive loop, the spectrum
// service and the settings, all on one thread (the modem thread). Other
// threads talk to it in three ways only:
//   post(fn)        run fn on the modem thread (commands)
//   push_audio()    hand it receive audio
//   the EventQueue  everything it has to say comes out there
// No fldigi types here, so the network side can include it.
#ifndef SIMPLEDIGI_HOST_H
#define SIMPLEDIGI_HOST_H
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "events.h"
#include "json.h"
#include "settings.h"
#include "tx.h"

struct Err { std::string code, message; };   // code: an error word of docs/PROTOCOL.md

class Host {
public:
	Host(EventQueue &events, const std::string &settings_path, bool verbose);
	~Host();

	bool start(std::string &err);   // loads settings, starts the modem thread in the saved mode
	void stop();                    // stops it and saves settings
	// The settings as loaded, for the thread that called start(): the live
	// copy (settings::engine) belongs to the modem thread from then on.
	const EngineSettings &startup() const { return at_start; }
	const std::string &startup_call() const { return at_start_call; }   // modem.myCall as loaded
	const std::string &settings_path() const { return path; }
	// A mode's name as PSK Reporter and a log want it: its ADIF SUBMODE, else
	// its ADIF MODE ("BPSK31" -> "PSK31"); "" for no such mode. Any thread.
	static std::string adif_name(const std::string &mode);

	void post(std::function<void()> fn);

	// ---- audio in: any thread ------------------------------------------
	// A source calls audio_begin() once, then push_audio() with the number it
	// got; audio from an earlier source is thrown away. Samples are mono, at
	// the source's own rate, full scale = 1.0. t0_ms is the time (Unix ms) of
	// the first sample: wall clock for a live source, a made-up time line for
	// a recording. The host keeps an audio clock from it (docs/INTERFACE.md).
	unsigned audio_begin();
	void push_audio(unsigned source, const float *mono, size_t n, int rate, bool wait_for_room, double t0_ms);
	void push_end(unsigned source);   // a finite source ended: flush the decoder, report "ended"
	// An IQ source: n complex samples (I, Q interleaved) at iq::RATE (16 kHz),
	// around the window's centre. The decoder hears its channel of it.
	void push_iq(unsigned source, const float *iq, size_t n, double t0_ms);
	// Tell everyone what the audio source is doing (event "audio").
	void audio_status(const char *source, const char *state, const std::string &detail, int rate);
	// What kind of source it is (iq: a TCI IQ window), its centre on the air
	// (0: not known) and the I/Q swap in use: reported in the "audio" event
	// and state. Any thread. audio_center also tells the decoder.
	void audio_kind(bool iq);
	void audio_center(double hz, double min_hz = 0, double max_hz = 0);
	void audio_swap(bool on);
	// The I/Q swap remembered for a TCI server ("host:port/device"), and
	// remembering it (kept in the settings file, engine.iqSwapServers). Any thread.
	bool iq_swap_for(const std::string &server);
	void remember_swap(const std::string &server, bool on);
	// The noise blanker on an IQ source's stream (engine.iqBlanker, at
	// engine.iqBlankerDb; engine/iq.h IqBlanker): its level in dB, or NaN
	// while it is off. Any thread; the TCI thread reads it with each block.
	double iq_blanker() const { return nb_db.load(); }

	// A recording as the audio source. Call from one thread only (the network thread).
	bool open_wav(const std::string &path, bool fast, bool loop, std::string &err);
	void close_wav();

	// Transmit state shared with the network and TCI threads (tx.h).
	TxControl tx;

	std::atomic<bool> spectrum_wanted{false};
	std::atomic<bool> wideband_wanted{false};   // stream 1: the IQ window's spectrum
	std::atomic<bool> scope_wanted{false};

	// ---- modem thread only (call these inside post()) ------------------
	// decoder: 0 is the one that always exists; the others are made with
	// decoder_create (docs/PROTOCOL.md, "Decoders").
	Json mode_list();
	bool set_mode(int decoder, const std::string &name, Err &err);
	bool set_rx(int decoder, const Json &fields, Err &err);
	// Another decoder on the audio decoder 0 hears, at its own carrier
	// (fields: carrierHz or rfHz). Receive only.
	bool decoder_create(const std::string &mode, const Json &fields, int &number, Err &err);
	bool decoder_destroy(int decoder, Err &err);
	Json decoder_list();
	// The receive gain of the source in use (engine.soundGainDb with a sound card, else engine.gainDb).
	bool set_gain(double db, Err &err);
	// Tells the clients (a settings event) that the engine changed its own
	// setting engine.NAME.
	void engine_setting_changed(const char *name);
	// rx.search: the next signal up or down; moved: whether one was found.
	bool search(int decoder, bool up, bool &moved, Err &err);
	// The radio as it reports itself (TCI thread, through post).
	struct RigInfo {
		unsigned long long vfo_hz = 0;   // 0: not known (no radio)
		bool usb = true;
		int filter_lo = 0, filter_hi = 0;   // its filter, audio Hz; 0, 0 not known
		int tx_filter_lo = 0, tx_filter_hi = 0;   // its transmit filter, audio Hz; 0, 0 not known
		int if_lo = 0, if_hi = 0;           // how far the VFO may be from the DDC centre; 0, 0 not known
		unsigned long long dds_hz = 0;      // IQ: the radio's DDC centre (the stream's centre); 0 not known
	};
	void set_rig(const RigInfo &ri);
	// Sound-card QSY: shift the radio's dial via CAT so the tuned signal moves
	// to modem.SweetSpot (or return to the pre-QSY dial and carrier when undo).
	struct QsyPlan {
		bool moved = false;
		bool undo = false;
		bool can_undo = false;
		unsigned long long new_dial = 0;
		double new_carrier = 0;
		bool has_tx_lock = false;
		double new_tx_lock_carrier = 0;
		unsigned long long save_dial = 0;
		double save_carrier = 0;
		bool save_usb = true;
	};
	bool qsy_plan(bool undo, QsyPlan &plan, Err &err);
	void qsy_apply(const QsyPlan &plan, Json &reply);
	// The source is (iq) or is not a TCI IQ window; sound: a sound card, which
	// has its own receive gain and transmit level (engine.soundGainDb,
	// engine.soundTxLevelDb). Network thread, through post.
	void set_source_kind(bool iq, bool sound = false);
	bool set_setting(const std::string &key, const Json &value, Err &err);
	bool save_settings(std::string &err);
	// settings.import: fldigi's or TCIdigi's settings (engine/fldigi_import.h).
	// path empty: the usual places. apply false: only say what would change
	// (reply); true: change them, as settings.set does each, and save.
	// keys not empty: only these of the changes ("modem.myCall", ...).
	bool import_fldigi(const std::string &path, bool apply, const std::vector<std::string> &keys, Json &reply, Err &err);
	// Transmit (docs/INTERFACE.md section 4). tx_id is the number the network
	// thread got from TxControl::request_start when the command arrived;
	// TxControl::begin carries out only that one, if nothing cancelled it.
	bool tx_start(unsigned tx_id, Err &err);
	bool tx_tune(unsigned tx_id, Err &err);
	// tx.start or tx.tune as the network thread hands it over: carried out
	// now, or, with an IQ source, once the radio has confirmed the VFO that
	// puts the transmission on the decoder's RF frequency (rf_hz > 0: on that
	// frequency instead). done is called once, on the modem thread, with the outcome.
	void tx_request(unsigned tx_id, bool tune, double rf_hz, std::function<void(bool, const Err &)> done);
	// The samples a transmission of text takes in decoder 0's mode, counted
	// by running a spare modem of that mode with no radio: fldigi's
	// number_of_samples(), for flamp's timing questions (engine/nbems.h).
	// The modem's own audio only: no IDs, no RSID. pic: a picture handed to
	// the modem first, as a transmission hands the one waiting.
	bool tx_samples(const std::string &text, unsigned long long &samples, int &rate, Err &err, const TxControl::Picture *pic = nullptr);
	// The transmit level of the source in use (engine.soundTxLevelDb with a sound card, else engine.txLevelDb).
	bool set_tx_level(double db, Err &err);
	// tx.picture: the picture waits in tx for the transmission, once decoder
	// 0's modem has said it takes a picture of that size in this mode.
	// The picture waits for the next transmission (keep false: only checked
	// and timed). seconds: how long the modem takes to send it, alone.
	bool tx_picture(TxControl::Picture &&p, Err &err, double *seconds = nullptr, bool keep = true);
	// ---- receive and transmit extras (S5h) ----------------------------------
	// audio.record: the 8 kHz audio decoder 0 hears (after the gain; with an
	// IQ source, its channel) into a 16-bit WAV file, until on is false. The
	// time spent transmitting is left out. Event audio.record.
	bool record(bool on, const std::string &path, bool overwrite, Err &err);
	// tx.wav: text in decoder 0's mode as a transmission would send it (the
	// level, the soft start, the IDs and RSID as the settings say) into a WAV
	// file instead of the radio, faster than real time. Nothing is keyed.
	// rate 0: the modem's own. reply gains seconds, sampleRate, samples.
	bool tx_wav(const std::string &text, const std::string &path, int rate, bool overwrite,
	            bool mode_id, bool cw_id, Json &reply, Err &err);
	// engine.monitor, engine.monitorOutput and engine.monitorLevelDb into
	// force: the receive audio on a sound card output. Event audio.monitor.
	void apply_monitor();
	Json record_json();
	Json monitor_json();
	Json mode_json(int decoder = 0);
	Json rx_json(int decoder = 0);
	void emit(Event &&e);   // stamped with the audio clock as it is now

	// ---- any thread ------------------------------------------------------------
	// The short names of every mode the engine has, in fldigi's order (its mode numbers).
	static std::vector<std::string> mode_names();
	// What each decoder's events have said so far (events.h): for a snapshot
	// after events were left out.
	// The records and everything in the queue, taken in one step: the records
	// are the decoders exactly as they are after the last event taken.
	std::map<int, DecoderTrack> take_with_tracks(EventQueue::Taken &out);
	// Test only: two messages of a made-up slot protocol and the end of their slot.
	void test_messages();

private:
	struct Chunk {
		unsigned source; int rate; bool end; double t0; std::vector<float> s;
		bool iq = false;   // s is I, Q interleaved
		size_t frames() const { return iq ? s.size() / 2 : s.size(); }
	};

	void run();
	void process(Chunk &c);
	void block(double *buf, int n);   // 512 samples at 8 kHz (fewer only at the end of a recording)
	void measure(const std::vector<float> &s, int rate, double gain);
	void report_tracking(bool force);   // every decoder's metric and frequency
	void emit_mode(int decoder);
	void emit_rx(int decoder);
	void emit_rx_all();                 // the dial moved: every decoder's rfHz is another one
	void listen(const double *buf, int n);
	void push_batch();
	bool tx_begin(unsigned tx_id, int limit_s, Err &err);
	bool tx_picture_ok(unsigned tx_id, Err &err);   // the picture a start needs, or the one waiting, fits the mode
	void service_tasks();               // run waiting commands (from inside a transmission)
	void tx_step();                     // one turn of the transmit loop
	void tx_finish(const char *why);    // back to receive
	void tx_poll();                     // a start waiting for the radio's VFO: begin it, or give up
	bool tx_place(unsigned tx_id, double rf_hz, Err &err);   // work out the VFO and the tone; ask for the VFO
	bool tx_fits_filter(unsigned tx_id, double tone, Err &err);   // the signal at tone inside the radio's transmit filter
	void iq_block(Chunk &c, float gain);   // gain: the input gain, for the decoders' own channels
	void apply_levels();                // the gain and level of the source in use, into force            // the window's spectrum, and the decoder's channel as 8 kHz audio
	void record_stop(const char *why);  // close the recording and say why

	EventQueue &events;
	EngineSettings at_start;
	std::string at_start_call;
	std::string path;
	bool verbose;

	std::thread thread;
	std::mutex m;
	std::condition_variable cv, room;
	std::deque<std::function<void()> > tasks;
	std::deque<Chunk> chunks;
	size_t queued = 0;              // samples waiting in chunks
	bool quit = false;
	std::atomic<unsigned> source_now{0};

	std::mutex track_m;
	std::map<int, DecoderTrack> tracks;

	std::mutex status_m;
	std::string st_source = "none", st_state = "closed", st_detail;
	int st_rate = 0;
	bool st_iq = false, st_swap = false;
	double st_center = 0, st_cmin = 0, st_cmax = 0;
	std::mutex swap_m;
	std::string swap_list;   // engine.iqSwapServers: the servers whose I/Q is swapped, separated by ';'
	std::atomic<double> gain_db{0.0};
	std::atomic<double> nb_db{std::nan("")};
	void apply_blanker();

	std::thread wav_thread;
	std::atomic<bool> wav_quit{false};

	// modem thread state
	struct Impl;
	Impl *d;
	std::vector<Event> batch;
};
#endif
