// wav8k -- test helper: any WAV file to 8 kHz mono 16-bit, the form
// modem_decode reads. Used by e2e.py to hand the fake radio's recording of a
// Hell transmission (48 kHz float) to modem_decode -ocr.
//
//   wav8k IN.wav OUT.wav
#include <cstdio>
#include <vector>
#include <sndfile.h>
#include <samplerate.h>

int main(int argc, char **argv)
{
	if (argc != 3) { fprintf(stderr, "usage: wav8k IN.wav OUT.wav\n"); return 2; }
	SF_INFO si = {};
	SNDFILE *f = sf_open(argv[1], SFM_READ, &si);
	if (!f || si.channels < 1 || si.samplerate < 1000 || si.frames < 1 || si.frames > 100000000) {
		fprintf(stderr, "wav8k: cannot use %s\n", argv[1]);
		return 1;
	}
	std::vector<float> in((size_t)si.frames * si.channels), mono((size_t)si.frames);
	sf_count_t n = sf_readf_float(f, in.data(), si.frames);
	sf_close(f);
	for (sf_count_t i = 0; i < n; i++) {
		float a = 0;
		for (int c = 0; c < si.channels; c++) a += in[(size_t)i * si.channels + c];
		mono[(size_t)i] = a / si.channels;
	}
	std::vector<float> out((size_t)(n * 8000.0 / si.samplerate) + 64);
	SRC_DATA d = {};
	d.data_in = mono.data(); d.input_frames = (long)n;
	d.data_out = out.data(); d.output_frames = (long)out.size();
	d.src_ratio = 8000.0 / si.samplerate;
	int err = src_simple(&d, SRC_SINC_MEDIUM_QUALITY, 1);
	if (err) { fprintf(stderr, "wav8k: %s\n", src_strerror(err)); return 1; }
	SF_INFO so = {};
	so.samplerate = 8000; so.channels = 1; so.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
	SNDFILE *o = sf_open(argv[2], SFM_WRITE, &so);
	if (!o) { fprintf(stderr, "wav8k: cannot write %s\n", argv[2]); return 1; }
	sf_writef_float(o, out.data(), d.output_frames_gen);
	sf_close(o);
	return 0;
}
