// rig_control.h -- serial port discovery, Hamlib rigctld management, and
// flrig XML-RPC client for sound card rig control.
//
// Safety rules (matching SimpleHPSDR's RigLink):
//   - rigctldPath (when non-empty) must have basename "rigctld" or "rigctld.exe".
//   - No shell is ever invoked: subprocesses run via fork/execv or CreateProcessW.
//   - When launching rigctld with a serial port (model != 1), "dtr_state=OFF" is
//     always appended last to -C, and -C options starting with dtr, rts, ptt,
//     or dcd are refused.
#ifndef SIMPLEDIGI_RIG_CONTROL_H
#define SIMPLEDIGI_RIG_CONTROL_H

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rig_control {

struct HamlibModel {
	int id = 0;
	std::string mfg;
	std::string model;
	std::string status;
};

struct HamlibInfo {
	bool found = false;
	std::string path;
	std::string version;
	std::string message;
	std::vector<HamlibModel> models;
};

// All serial device names exposed by the host, deduplicated and sorted.
std::vector<std::string> list_serial_ports();

// True if empty, or basename (after last / or \) is "rigctld" or "rigctld.exe".
bool is_valid_rigctld_path(const std::string &path);

// True if empty, or <= 200 chars of comma-separated name=value pairs with no
// dtr*/rts*/ptt*/dcd* option names and no shell metacharacters.
bool is_valid_hamlib_conf(const std::string &conf);

// Locate rigctld: custom_path if given and valid, else PATH + standard dirs.
std::string find_rigctld(const std::string &custom_path);

// Cached rigctld --version and -l output (refreshed when refresh is true).
HamlibInfo hamlib_info(const std::string &custom_path, bool refresh = false);

// "Mfg Model" from cached hamlib_info, or empty if unknown.
std::string model_label(int model_id, const std::string &custom_path);

// Managed rigctld subprocess (for rigControl = "hamlib").
class RigctldProcess {
public:
	struct Options {
		int model = 0;
		std::string serial_port;
		int baud = 115200;
		std::string conf;
		std::string rigctld_path;
		std::string pid_file;
	};

	RigctldProcess() = default;
	~RigctldProcess();

	RigctldProcess(const RigctldProcess &) = delete;
	RigctldProcess &operator=(const RigctldProcess &) = delete;

	static void stop_stale(const std::string &pid_file);

	bool start(const Options &opt, int &listen_port, std::string &err);
	bool is_running();
	std::string last_words();
	std::string why_stopped();
	void stop();

private:
	void record_line(const std::string &line);
	void reader_loop(long long fd_or_handle);
	void write_pid(long long pid);
	void delete_pid(long long only_pid);

	std::mutex m;
	long long pid = -1;
	void *win_proc = nullptr;     // Windows HANDLE (unused on POSIX)
	std::string pid_file;
	std::deque<std::string> lines;
	bool have_exit = false;
	int exit_code = 0;
	std::thread reader;
};

// flrig XML-RPC client (HTTP/1.1 POST /RPC2, Connection: close).
class FlrigClient {
public:
	static bool get_xcvr(const std::string &host, int port, std::string &name, std::string &err);
	static bool get_modes(const std::string &host, int port, std::vector<std::string> &modes, std::string &err);
	static bool get_vfo(const std::string &host, int port, unsigned long long &hz, std::string &err);
	static bool get_mode(const std::string &host, int port, std::string &mode, std::string &err);
	static bool set_vfo(const std::string &host, int port, unsigned long long hz, std::string &err);
	static bool set_mode(const std::string &host, int port, const std::string &mode, std::string &err);
	static bool set_ptt(const std::string &host, int port, bool on, std::string &err);
};

// Mode helpers matching SimpleHPSDR's FlrigModes.
bool flrig_mode_is_lsb(const std::string &mode);
std::string flrig_pick_mode(const std::string &want, const std::vector<std::string> &offered);

// Default PID file sibling to settings_path (e.g. ".../rigctld.pid").
std::string pid_file_for(const std::string &settings_path);

} // namespace rig_control

#endif
