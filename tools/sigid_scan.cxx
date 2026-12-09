// ----------------------------------------------------------------------------
//
//	sigid-scan.cxx -- run SigID over WAV files, for testing
//
// Copyright (C) 2026
//		Chris, KC2RGW
//
// This file is part of fldigi.
//
// Fldigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

// Built by "make check" and never installed. Feeds each WAV through the
// SigID core in receiver-sized blocks and prints one JSON line per hit, then
// a summary line per file. With --candidates it also prints the signals
// found so far, every --every seconds and at the end of each file. Reads
// 16-bit PCM WAV only.
//
// --trials runs SigID's trial decoders beside it (sigid/trials.h), as a
// receiver does, and prints each verdict as a JSON line with "trial";
// --trial-at HZ:MODE,MODE,... starts trials of those modes at HZ from the
// start of each file whatever SigID finds (on plain noise, for one).

#include <config.h>

#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

#include "sigid.h"
#include "trials.h"
#include "registry.h"
#include "settings_store.h"
#include "sigid_signatures.h"
#include "sigid_internal.h"

// sigid-scan links only the core, not globals.cxx, so it has no mode_info
// table. Hits name the mode by its signature name and enum value.

static bool read_u32(FILE *f, unsigned &v)
{
	unsigned char b[4];
	if (fread(b, 1, 4, f) != 4)
		return false;
	v = b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned)b[3] << 24);
	return true;
}

// Mono floats and the sample rate. Stereo is averaged to mono.
static bool read_wav(const char *path, std::vector<float> &out, int &rate, std::string &err)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		err = "cannot open";
		return false;
	}
	char id[4];
	unsigned size = 0;
	if (fread(id, 1, 4, f) != 4 || memcmp(id, "RIFF", 4) || !read_u32(f, size)
	    || fread(id, 1, 4, f) != 4 || memcmp(id, "WAVE", 4)) {
		fclose(f);
		err = "not a WAV file";
		return false;
	}
	int channels = 0, bits = 0, format = 0;
	rate = 0;
	while (fread(id, 1, 4, f) == 4 && read_u32(f, size)) {
		if (!memcmp(id, "fmt ", 4)) {
			unsigned char fmt[16];
			if (size < 16 || fread(fmt, 1, 16, f) != 16)
				break;
			format = fmt[0] | (fmt[1] << 8);
			channels = fmt[2] | (fmt[3] << 8);
			rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | (fmt[7] << 24);
			bits = fmt[14] | (fmt[15] << 8);
			fseek(f, size - 16 + (size & 1), SEEK_CUR);
		} else if (!memcmp(id, "data", 4)) {
			if (format != 1 || bits != 16 || channels < 1 || rate <= 0) {
				fclose(f);
				err = "only 16-bit PCM is supported";
				return false;
			}
			std::vector<short> raw(size / 2);
			size_t got = fread(raw.data(), 2, raw.size(), f);
			raw.resize(got);
			out.resize(got / channels);
			for (size_t i = 0; i < out.size(); i++) {
				float acc = 0;
				for (int c = 0; c < channels; c++)
					acc += raw[i * channels + c] / 32768.0f;
				out[i] = acc / channels;
			}
			fclose(f);
			return true;
		} else {
			fseek(f, size + (size & 1), SEEK_CUR);
		}
	}
	fclose(f);
	err = "no data chunk";
	return false;
}

struct scan_state {
	const char *file;
	int hits;
};

static void on_hit(const sigid_hit &h, void *arg)
{
	scan_state *s = static_cast<scan_state *>(arg);
	s->hits++;
	printf("{\"file\":\"%s\",\"mode\":%d,\"name\":\"%s\",\"freq\":%.1f,\"bw\":%.1f,"
	       "\"snr\":%.1f,\"conf\":%.3f,\"alt\":%d}\n",
	       s->file, (int)h.mode, h.name, h.freq, h.bandwidth, h.snr,
	       h.confidence, (int)h.alternate);
}

static int top_n = 0;

// Trials: the registry's modems at default settings.
static simpledigi::Modem *make_modem(int mode, const simpledigi::ModemContext &ctx)
{
	const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
	return m && m->make ? m->make(m->mode, ctx) : 0;
}

struct trial_state {
	const char *file;
	const SigId *sigid;
};

static void json_text(const std::string &t)
{
	putchar('"');
	for (size_t i = 0; i < t.size(); i++) {
		unsigned char c = (unsigned char)t[i];
		if (c == '"' || c == '\\')
			printf("\\%c", c);
		else if (c >= 32 && c < 127)
			putchar(c);
		else
			printf("\\u%04x", c);
	}
	putchar('"');
}

static void on_trial(const SigIdTrials::outcome &o, void *arg)
{
	trial_state *s = static_cast<trial_state *>(arg);
	printf("{\"file\":\"%s\",\"trial\":%d,\"t\":%.2f,\"freq\":%.1f,\"winner\":\"%s\","
	       "\"stopped\":\"%s\",\"seconds\":%.1f,\"tried\":%d,\"detail\":",
	       s->file, o.id, (double)s->sigid->samples_seen() / SigId::analysis_rate, o.freq,
	       o.winner_name, o.stopped, o.seconds, o.tried);
	json_text(o.detail);
	printf(",\"text\":");
	json_text(o.text.size() > 200 ? o.text.substr(o.text.size() - 200) : o.text);
	printf(",\"texts\":{");
	for (size_t k = 0; k < o.texts.size(); k++) {
		printf("%s\"%s\":", k ? "," : "", o.texts[k].first);
		const std::string &t = o.texts[k].second;
		json_text(t.size() > 300 ? t.substr(t.size() - 300) : t);
	}
	printf("}}\n");
}

static void print_candidates(const char *file, double t, const SigId &sigid)
{
	sigid_candidate c[64];
	size_t n = sigid.candidates(c, 64);
	for (size_t i = 0; i < n && i < 64 && top_n > 0; i++) {
		const char *names[16];
		double scores[16];
		size_t k = sigid.top_matches(c[i].id, names, scores, std::min(top_n, 16));
		printf("#  %.0f Hz:", c[i].center);
		for (size_t j = 0; j < k; j++)
			printf(" %s %.3f", names[j], scores[j]);
		printf("\n");
	}
	for (size_t i = 0; i < n && i < 64; i++)
		printf("{\"file\":\"%s\",\"t\":%.2f,\"cand\":%d,\"lo\":%.1f,\"hi\":%.1f,"
		       "\"center\":%.1f,\"snr\":%.1f,\"age\":%.1f,\"parts\":%d,"
		       "\"mode\":\"%s\",\"conf\":%.2f,\"alt\":\"%s\",\"ambiguous\":%d,"
		       "\"stable\":%d}\n",
		       file, t, c[i].id, c[i].lo, c[i].hi, c[i].center, c[i].snr,
		       c[i].age, c[i].parts, c[i].name, c[i].confidence,
		       c[i].alternate_name, c[i].ambiguous, c[i].stable);
}

static void usage()
{
	fprintf(stderr, "usage: sigid-scan [--block N] [--candidates] [--every S] FILE.wav...\n"
		"       sigid-scan --signatures\n"
		"Runs the SigID core over each file and prints hits as JSON lines.\n"
		"--candidates also prints the signals found, at the end of each file\n"
		"and every S seconds when --every is given.\n"
		"--signatures prints the signature table as JSON lines.\n"
		"--trials runs the trial decoders on look-alikes SigID leaves undecided;\n"
		"--trial-at HZ:MODE,MODE,... tries those modes at HZ from the start\n"
		"(names as in --signatures); --trial-squelch L runs them with the squelch\n"
		"on at level L.\n"
		"--judge TEXT prints how the trials judge TEXT.\n");
}

int main(int argc, char **argv)
{
	size_t block = 512;
	bool show_candidates = false;
	double every = 0;
	std::vector<const char *> files;
	bool trials = false;
	double trial_at = 0, trial_sql = -1;
	std::vector<trx_mode> trial_modes;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--judge") && i + 1 < argc) {
			double share = 0, ev = 0;
			int chars = 0;
			bool wins = SigIdTrials::judge(argv[++i], &share, &ev, &chars);
			printf("{\"judge\":");
			json_text(argv[i]);
			printf(",\"share\":%.3f,\"evidence\":%.1f,\"chars\":%d,\"readsAsText\":%s}\n",
			       share, ev, chars, wins ? "true" : "false");
			if (i + 1 == argc)
				return 0;
			continue;
		}
		if (!strcmp(argv[i], "--trials")) {
			trials = true;
			continue;
		}
		if (!strcmp(argv[i], "--trial-squelch") && i + 1 < argc) {
			trial_sql = atof(argv[++i]);
			continue;
		}
		if (!strcmp(argv[i], "--trial-at") && i + 1 < argc) {
			std::string spec = argv[++i];
			size_t colon = spec.find(':');
			trial_at = atof(spec.substr(0, colon).c_str());
			std::string rest = colon == std::string::npos ? "" : spec.substr(colon + 1);
			while (!rest.empty()) {
				size_t comma = rest.find(',');
				std::string name = rest.substr(0, comma);
				rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
				int k = 0;
				for (; k < sigid::signature_count; k++)
					if (!strcasecmp(sigid::signatures[k].name, name.c_str()))
						break;
				if (k == sigid::signature_count) {
					fprintf(stderr, "no signature %s\n", name.c_str());
					return 2;
				}
				trial_modes.push_back(sigid::signatures[k].mode);
			}
			trials = true;
			continue;
		}
		if (!strcmp(argv[i], "--block") && i + 1 < argc)
			block = (size_t)atoi(argv[++i]);
		else if (!strcmp(argv[i], "--candidates"))
			show_candidates = true;
		else if (!strcmp(argv[i], "--trace"))
			sigid::trace = true;
		else if (!strcmp(argv[i], "--top") && i + 1 < argc) {
			top_n = atoi(argv[++i]);
			show_candidates = true;
		}
		else if (!strcmp(argv[i], "--every") && i + 1 < argc)
			every = atof(argv[++i]);
		else if (!strcmp(argv[i], "--signatures")) {
			static const char *fam[] = { "OOK", "HELL_OOK", "FSK2", "MFSK", "OLIVIA", "IFK",
				"THROB", "PSK", "PSK_MULTI", "MT63" };
			for (int k = 0; k < sigid::signature_count; k++) {
				const sigid::signature &s = sigid::signatures[k];
				printf("{\"row\":%d,\"mode\":%d,\"name\":\"%s\",\"family\":\"%s\","
				       "\"tones\":%d,\"spacing\":%.4f,\"baud\":%.4f,\"bw\":%.2f,"
				       "\"order\":%d,\"group\":%d}\n",
				       k, (int)s.mode, s.name, fam[s.fam], s.tones, s.spacing, s.baud,
				       s.bandwidth, s.order, s.group);
			}
			return 0;
		}
		else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage();
			return 0;
		} else
			files.push_back(argv[i]);
	}
	if (files.empty() || block < 1) {
		usage();
		return 2;
	}

	int failed = 0;
	for (size_t n = 0; n < files.size(); n++) {
		std::vector<float> audio;
		int rate = 0;
		std::string err;
		if (!read_wav(files[n], audio, rate, err)) {
			fprintf(stderr, "%s: %s\n", files[n], err.c_str());
			failed++;
			continue;
		}
		scan_state st = { files[n], 0 };
		SigId sigid(on_hit, &st);
		static simpledigi::SettingsStore settings;
		trial_state ts = { files[n], &sigid };
		SigIdTrials tr(trials ? make_modem : 0, &settings, on_trial, &ts);
		if (trial_sql >= 0)
			tr.set_squelch(true, trial_sql);
		if (!trial_modes.empty())
			tr.start(0, trial_at, &trial_modes[0], (int)trial_modes.size(), sigid);
		clock_t cpu0 = clock();
		double next_print = every, next_trial = 1.0;
		for (size_t at = 0; at < audio.size(); at += block) {
			size_t len = audio.size() - at < block ? audio.size() - at : block;
			sigid.receive(&audio[at], len, rate);
			double t = (double)(at + len) / rate;
			if (trials && t >= next_trial) {
				tr.update(sigid);
				next_trial += 1.0;
			}
			if (show_candidates && every > 0 && t >= next_print) {
				print_candidates(files[n], t, sigid);
				next_print += every;
			}
		}
		int still_running = tr.running();
		if (trials) {
			tr.update(sigid);
			tr.judge_all(sigid);
			// The winners still decoding at the end, and their text.
			std::vector<SigIdTrials::station> kept;
			tr.stations(kept);
			for (size_t k = 0; k < kept.size(); k++) {
				printf("{\"file\":\"%s\",\"kept\":%d,\"mode\":\"%s\",\"freq\":%.1f,\"seconds\":%.1f,\"text\":",
				       files[n], kept[k].id, kept[k].name, kept[k].freq, kept[k].seconds);
				const std::string &t = kept[k].text;
				json_text(t.size() > 400 ? t.substr(t.size() - 400) : t);
				printf("}\n");
			}
		}
		if (show_candidates)
			print_candidates(files[n], (double)audio.size() / rate, sigid);
		printf("{\"file\":\"%s\",\"summary\":true,\"rate\":%d,\"seconds\":%.2f,"
		       "\"analysed\":%llu,\"hits\":%d,\"cpu\":%.2f,\"trialsRunning\":%d}\n",
		       files[n], rate, (double)audio.size() / rate,
		       sigid.samples_seen(), st.hits, (double)(clock() - cpu0) / CLOCKS_PER_SEC,
		       still_running);
	}
	if (sigid::trace) {
		static const char *fam[] = { "OOK", "HELL_OOK", "FSK2", "MFSK", "OLIVIA", "IFK",
			"THROB", "PSK", "PSK_MULTI", "MT63" };
		for (int k = 0; k < sigid::FAM_COUNT; k++)
			fprintf(stderr, "cpu %-10s %.2f s\n", fam[k], sigid::family_seconds[k]);
	}
	return failed ? 1 : 0;
}
