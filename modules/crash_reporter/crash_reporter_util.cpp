/**************************************************************************/
/*  crash_reporter_util.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "crash_reporter_util.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/templates/local_vector.h"
#include "modules/modules_enabled.gen.h"
#ifdef MODULE_REGEX_ENABLED
#include "modules/regex/regex.h"
#endif

#include <cstring>

#ifdef UNIX_ENABLED
#include <unistd.h>
#endif

namespace CrashReporterUtil {

String report_id_from_dump_path(const String &p_dump_path) {
	return p_dump_path.get_file().get_basename();
}

bool is_exit_marker(const String &p_file) {
	return p_file.begins_with("exit-") && p_file.get_extension() == "exit";
}

String sidecar_path_for_dump(const String &p_dump_path) {
	return p_dump_path.get_basename() + ".json";
}

String state_path_for_dump(const String &p_dump_path) {
	return p_dump_path.get_basename() + ".state";
}

// The IDs that the player agreed to send with this report.
String player_path_for_dump(const String &p_dump_path) {
	return p_dump_path.get_basename() + ".player";
}

String state_to_string(ReportState p_state) {
	switch (p_state) {
		case STATE_UPLOADING:
			return "uploading";
		case STATE_SUBMITTED:
			return "submitted";
		case STATE_FAILED:
			return "failed";
		case STATE_REFUSED:
			return "refused";
		case STATE_PENDING:
		default:
			return "pending";
	}
}

ReportState state_from_string(const String &p_state) {
	const String s = p_state.strip_edges().to_lower();
	if (s == "uploading") {
		return STATE_UPLOADING;
	}
	if (s == "submitted") {
		return STATE_SUBMITTED;
	}
	if (s == "failed") {
		return STATE_FAILED;
	}
	if (s == "refused") {
		return STATE_REFUSED;
	}
	return STATE_PENDING;
}

Error write_text_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	ERR_FAIL_COND_V(f.is_null(), ERR_CANT_CREATE);
	f->store_string(p_text);
	return OK;
}

String read_text_file(const String &p_path, Error *r_err) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (r_err) {
		*r_err = err;
	}
	if (f.is_null()) {
		return String();
	}
	return f->get_as_utf8_string();
}

Error write_state(const String &p_dump_path, ReportState p_state, const String &p_reason) {
	String text = state_to_string(p_state);
	if (!p_reason.is_empty()) {
		text += "\n" + p_reason.replace("\n", " ");
	}
	return write_text_file(state_path_for_dump(p_dump_path), text);
}

ReportState read_state(const String &p_dump_path, String *r_reason) {
	Error err = OK;
	const String text = read_text_file(state_path_for_dump(p_dump_path), &err);
	if (err != OK) {
		return STATE_PENDING;
	}
	if (r_reason) {
		*r_reason = text.get_slice_count("\n") > 1 ? text.get_slice("\n", 1).strip_edges() : String();
	}
	return state_from_string(text.get_slice("\n", 0));
}

Dictionary parse_metadata_json(const String &p_json) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_json);
	if (err != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

String metadata_to_json(const Dictionary &p_meta) {
	return JSON::stringify(p_meta, "\t", false);
}

static void _append_ascii(Vector<uint8_t> &r_out, const String &p_text) {
	const CharString cs = p_text.utf8();
	const int64_t start = r_out.size();
	r_out.resize(start + cs.length());
	memcpy(r_out.ptrw() + start, cs.get_data(), cs.length());
}

MultipartBody build_multipart(const Vector<uint8_t> &p_dump, const String &p_dump_filename, const String &p_metadata_json, const Vector<uint8_t> &p_log, const String &p_log_filename, const String &p_boundary) {
	MultipartBody body;
	body.content_type = "multipart/form-data; boundary=" + p_boundary;

	_append_ascii(body.data, "--" + p_boundary + "\r\n");
	_append_ascii(body.data, "Content-Disposition: form-data; name=\"metadata\"\r\n");
	_append_ascii(body.data, "Content-Type: application/json\r\n\r\n");
	_append_ascii(body.data, p_metadata_json);
	_append_ascii(body.data, "\r\n");

	if (!p_dump.is_empty()) {
		_append_ascii(body.data, "--" + p_boundary + "\r\n");
		_append_ascii(body.data, "Content-Disposition: form-data; name=\"dump\"; filename=\"" + p_dump_filename + "\"\r\n");
		_append_ascii(body.data, "Content-Type: application/octet-stream\r\n\r\n");
		{
			const int64_t start = body.data.size();
			body.data.resize(start + p_dump.size());
			memcpy(body.data.ptrw() + start, p_dump.ptr(), p_dump.size());
		}
		_append_ascii(body.data, "\r\n");
	}

	if (!p_log.is_empty()) {
		_append_ascii(body.data, "--" + p_boundary + "\r\n");
		_append_ascii(body.data, "Content-Disposition: form-data; name=\"log\"; filename=\"" + p_log_filename + "\"\r\n");
		_append_ascii(body.data, "Content-Type: text/plain\r\n\r\n");
		{
			const int64_t start = body.data.size();
			body.data.resize(start + p_log.size());
			memcpy(body.data.ptrw() + start, p_log.ptr(), p_log.size());
		}
		_append_ascii(body.data, "\r\n");
	}

	_append_ascii(body.data, "--" + p_boundary + "--\r\n");
	return body;
}

static uint64_t _file_mtime(const String &p_path) {
	return FileAccess::get_modified_time(p_path);
}

namespace {

struct LocalReport {
	String path;
	uint64_t modified = 0;
	bool is_script = false;
	bool submitted = false;
	bool unfinished = false;
};

// Waiting reports come before sent ones, then the newest first. Dump names are
// random, so only the file time tells which report is older.
struct LocalReportOrder {
	bool operator()(const LocalReport &p_a, const LocalReport &p_b) const {
		if (p_a.submitted != p_b.submitted) {
			return p_b.submitted;
		}
		if (p_a.modified != p_b.modified) {
			return p_a.modified > p_b.modified;
		}
		return p_a.path > p_b.path;
	}
};

Vector<LocalReport> list_local_reports(const String &p_crash_dir) {
	Vector<LocalReport> reports;
	Ref<DirAccess> dir = DirAccess::open(p_crash_dir);
	if (dir.is_null()) {
		return reports;
	}
	dir->list_dir_begin();
	for (String fname = dir->get_next(); !fname.is_empty(); fname = dir->get_next()) {
		if (dir->current_is_dir()) {
			continue;
		}
		LocalReport report;
		report.is_script = fname.begins_with("script-") && fname.get_extension() == "script";
		if (!report.is_script && !is_exit_marker(fname) && fname.get_extension().to_lower() != "dmp") {
			continue;
		}
		report.path = p_crash_dir.path_join(fname);
		report.modified = _file_mtime(report.path);
		report.unfinished = is_unfinished_report(report.path);
		report.submitted = read_state(report.path) == STATE_SUBMITTED;
		reports.push_back(report);
	}
	dir->list_dir_end();
	reports.sort_custom<LocalReportOrder>();
	return reports;
}

bool is_expired(const LocalReport &p_report, int p_retain_days) {
	const uint64_t now = Time::get_singleton() ? Time::get_singleton()->get_unix_time_from_system() : 0;
	const uint64_t retain_sec = p_retain_days > 0 ? (uint64_t)p_retain_days * 86400 : 0;
	return retain_sec > 0 && p_report.modified > 0 && now > p_report.modified && now - p_report.modified > retain_sec;
}

bool is_older_than(const LocalReport &p_report, uint64_t p_seconds) {
	const uint64_t now = Time::get_singleton() ? Time::get_singleton()->get_unix_time_from_system() : 0;
	return p_report.modified > 0 && now > p_report.modified + p_seconds;
}

} //namespace

// The limit counts crashes and script errors apart, so that a script error
// never hides or removes a crash.
TypedArray<Dictionary> scan_pending_reports(const String &p_crash_dir, int p_max_pending, int p_retain_days) {
	TypedArray<Dictionary> out;
	int found[2] = { 0, 0 };
	for (const LocalReport &report : list_local_reports(p_crash_dir)) {
		if (report.submitted || report.unfinished || is_expired(report, p_retain_days)) {
			continue;
		}
		if (p_max_pending > 0 && found[report.is_script] >= p_max_pending) {
			continue;
		}
		found[report.is_script]++;
		Dictionary row;
		row["id"] = report_id_from_dump_path(report.path);
		row["dump_path"] = report.path;
		row["metadata_path"] = sidecar_path_for_dump(report.path);
		String reason;
		row["state"] = state_to_string(read_state(report.path, &reason));
		row["state_reason"] = reason;
		Error err = OK;
		const String meta_text = read_text_file(sidecar_path_for_dump(report.path), &err);
		if (err == OK) {
			row["metadata"] = parse_metadata_json(meta_text);
		} else {
			row["metadata"] = Dictionary();
		}
		out.push_back(row);
	}
	return out;
}

// The reporter program writes these two states for reports that the player has
// seen. The states of the engine's own uploads do not count. A script error
// alone does not open the window.
bool has_unseen_crash(const TypedArray<Dictionary> &p_pending) {
	for (int i = 0; i < p_pending.size(); i++) {
		const Dictionary row = p_pending[i];
		const String dump = row["dump_path"];
		if (dump.get_extension().to_lower() != "dmp") {
			continue;
		}
		Error err = OK;
		const String state = read_text_file(state_path_for_dump(dump), &err).strip_edges();
		if (state != "shown" && state != "files not sent") {
			return true;
		}
	}
	return false;
}

void prune_old_reports(const String &p_crash_dir, int p_max_pending, int p_retain_days) {
	int kept[2] = { 0, 0 };
	for (const LocalReport &report : list_local_reports(p_crash_dir)) {
		if (report.unfinished) {
			// Another copy of the game may be writing it right now.
			if (is_older_than(report, 60)) {
				discard_report_files(report.path);
			}
			continue;
		}
		if (is_expired(report, p_retain_days) || (p_max_pending > 0 && kept[report.is_script] >= p_max_pending)) {
			discard_report_files(report.path);
			continue;
		}
		kept[report.is_script]++;
	}
}

// The header of a dump is written last. Without it nobody can read the dump, for
// example after the system ended the game while the report was written. The
// details say whether it is a freeze, which the player has to agree to first.
// Without complete details a freeze would look like a crash, so never send it.
bool is_unfinished_report(const String &p_path) {
	if (p_path.get_extension().to_lower() == "dmp") {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
		if (f.is_valid() && (f->get_length() < 4 || f->get_32() == 0)) {
			return true;
		}
	}
	const Dictionary report = parse_metadata_json(read_text_file(sidecar_path_for_dump(p_path)));
	const Dictionary details = report.get("metadata", Dictionary());
	return String(details.get("kind", String())).is_empty();
}

Error discard_report_files(const String &p_dump_path) {
	Error err = OK;
	Ref<DirAccess> dir = DirAccess::open(p_dump_path.get_base_dir());
	if (dir.is_null()) {
		return ERR_CANT_OPEN;
	}
	dir->remove(p_dump_path.get_file());
	dir->remove(sidecar_path_for_dump(p_dump_path).get_file());
	dir->remove(state_path_for_dump(p_dump_path).get_file());
	dir->remove(p_dump_path.get_file().get_basename() + ".log");
	dir->remove(player_path_for_dump(p_dump_path).get_file());
	return err;
}

Vector<uint8_t> read_file_capped(const String &p_path, int64_t p_max_bytes, Error *r_err) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (r_err) {
		*r_err = err;
	}
	if (f.is_null()) {
		return Vector<uint8_t>();
	}
	const int64_t len = MIN((int64_t)f->get_length(), p_max_bytes);
	Vector<uint8_t> data;
	data.resize(len);
	if (len > 0) {
		f->get_buffer(data.ptrw(), len);
	}
	return data;
}

#ifdef MODULE_REGEX_ENABLED
struct RedactRule {
	const char *pattern;
	const char *replacement;
};

// The same rules as games_common CleanReportText, which cleans once more on arrival.
// Each one keeps what is useful for finding the fault, such as the path below a home folder.
static const RedactRule redact_rules[] = {
	{ R"(eyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}(?:\.[A-Za-z0-9_\-]*)?)", "<redacted>" },
	{ R"(\b(?:bgames|bgs|upl)_[A-Za-z0-9_\-]{8,})", "<redacted>" },
	// A name and password in an address, before the email rule sees the part after the colon.
	{ R"((?i)([a-z][a-z0-9+.\-]*://)[^/\s:@]*:[^/\s@]+@)", "$1<redacted>@" },
	{ R"re((?i)[?&](?:t|s|token|key|code)=[^&\s"'#]+)re", "<redacted>" },
	{ R"(\b7656119\d{10}\b)", "<redacted>" },
	{ R"re((?i)"?discord_id"?\s*[:=]\s*"?[^"\s,&]+)re", "<redacted>" },
	{ R"((?i)(authorization\s*:\s*(?:basic|digest)\s+)\S+)", "$1<redacted>" },
	{ R"((?i)bearer\s+[A-Za-z0-9._\-+/=]{8,})", "<redacted>" },
	{ R"((?i)(?:api[_-]?key|x-api-key|x-server-key|x-crash-authorization|x-ingest-secret)\s*[:=]\s*\S+)", "<redacted>" },
	{ R"((?i)(?:session|connect\.sid|auth_token|jwt)=[^;\s]+)", "<redacted>" },
	// A start option without "=", also as an item of a printed list.
	{ R"re((?i)((?:^|[^\w\-])--?(?:[a-z0-9]+[_\-])*(?:password|passwd|passphrase|pwd|secret|token|key|credentials?|cookie|otp)["']?(?:[ \t]*[=,][ \t]*|[ \t]+))(?:"[^"\r\n]*"|'[^'\r\n]*'|-?[^\s"',\-][^\s"',]*))re", "$1<redacted>" },
	{ R"re((?i)((?:password|passwd|secret)"?\s*[=:]\s*"?)[^\s"]+)re", "$1<redacted>" },
	// "Unexpected token: X" is how a parser reports an error, so a bare "token:" stays.
	{ R"re((?i)(token\s*=\s*"?)[^\s"&;]+)re", "$1<redacted>" },
	{ R"re((?i)([a-z0-9]+[_-]token"?\s*:\s*"?)[^\s"]+)re", "$1<redacted>" },
	{ R"re((?i)("token"\s*:\s*")[^"]*)re", "$1<redacted>" },
	// Codes for signing in and joining, with or without their name.
	{ R"re((?i)((?:user|lobby|join)[_-]?code"?\s*[=:]\s*"?)[a-z0-9]{4}(?:[-+ ]|%20|%2d)?[a-z0-9]{4}\b)re", "$1<redacted>" },
	{ R"((?i)(?<![\w\-])[BCDFGHJKMNPQRSTVWXZ2-9]{4}-[BCDFGHJKMNPQRSTVWXZ2-9]{4}(?![\w\-]))", "<code>" },
	{ R"([A-Za-z0-9._%+\-]+@[A-Za-z0-9.\-]+\.[A-Za-z]{2,})", "<redacted>" },
	{ R"re((?i)([a-z]:[\\/]+users[\\/]+)[^\\/\r\n"'<>|:*?]+)re", "$1<user>" },
	// The name of a folder on a Mac can have spaces. More than one word counts only when a slash follows.
	{ R"re((/(?:home|Users)/)[^/\s"':<>]+(?:(?: [^/\s"':<>]+){1,3}(?=/))?)re", "$1<user>" },
	// Numbers after "v", "version", "build", "driver" or "engine" are a version, not an address.
	{ R"re((?i)(?:\bv|version|build|driver|engine)["']?\s*[:=]?\s*["']?v?\d+(?:\.\d+)+(*SKIP)(*FAIL)|(?<![\w.\-])(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(?![\w\-]|\.\w))re", "<ip>" },
	// Needs a digit, and "::" or eight groups, so that class names and times stay.
	{ R"((?i)(?<![\w:.])(?=[0-9a-f:]*\d)(?:(?:[0-9a-f]{1,4}:){7}[0-9a-f]{1,4}|(?=[23]|f[c-f])(?:(?:[0-9a-f]{1,4}:){1,6}(?::[0-9a-f]{1,4}){1,6}|(?:[0-9a-f]{1,4}:){1,7}:)|:(?::[0-9a-f]{1,4}){1,7})(?![\w:]))", "<ip>" },
};

// Compiled once: a game can add a breadcrumb in every frame. The upload thread
// cleans the log at the same time as the main thread cleans tags.
static Mutex redact_mutex;
static LocalVector<Ref<RegEx>> redact_compiled;

// What this computer knows about its user. No pattern finds a name in the middle of a text.
struct KnownName {
	String name;
	const char *replacement = nullptr;
	bool only_in_paths = false; // Next to a slash. Anywhere else it is more likely an ordinary word.
};
static LocalVector<String> known_homes;
static LocalVector<KnownName> known_names; // The longest first, so that "sam-pc" goes before "sam".

void free_redact_rules() {
	MutexLock lock(redact_mutex);
	redact_compiled.reset();
	known_homes.reset();
	known_names.reset();
}

// Accounts and computers have such names too, mostly on servers. They say nothing about a person.
static bool _is_ordinary_word(const String &p_name) {
	static const char *const words[] = { "admin", "administrator", "app", "client", "computer", "container", "data", "deck", "default", "desktop", "game", "games", "gamer", "guest", "home", "host", "laptop", "main", "node", "player", "public", "server", "steam", "system", "test", "users", "web", "windows", "worker" };
	for (const char *word : words) {
		if (p_name.nocasecmp_to(word) == 0) {
			return true;
		}
	}
	return false;
}

static void _add_known_name(const String &p_name, const char *p_replacement, bool p_only_in_paths = false) {
	const String name = p_name.strip_edges();
	// A very short name is part of too many words. The others name nobody, and stand in "/root/Main" and "user://".
	if (name.length() < 3 || name.nocasecmp_to("root") == 0 || name.nocasecmp_to("user") == 0 || name.nocasecmp_to("localhost") == 0) {
		return;
	}
	const bool only_in_paths = p_only_in_paths || _is_ordinary_word(name);
	uint32_t at = known_names.size();
	for (uint32_t i = 0; i < known_names.size(); i++) {
		if (known_names[i].name.nocasecmp_to(name) == 0) {
			known_names[i].only_in_paths = known_names[i].only_in_paths && only_in_paths;
			return;
		}
		if (at == known_names.size() && known_names[i].name.length() < name.length()) {
			at = i;
		}
	}
	known_names.insert(at, { name, p_replacement, only_in_paths });
}

static void _read_known_names() {
	const OS *os = OS::get_singleton();
	for (const char *key : { "USERPROFILE", "HOME" }) {
		const String home = os->get_environment(key).strip_edges().replace("\\", "/").trim_suffix("/");
		// Not a folder right below the root, such as "/root".
		if (home.rfind_char('/') > 0) {
			known_homes.push_back(home);
			// A folder such as "/srv/game" belongs to a service. Any other can have the name of a person,
			// also "/var/home/jane" or "/nfs/staff/jane".
			const String above = home.get_base_dir().to_lower() + "/";
			bool of_a_service = false;
			for (const char *start : { "/srv/", "/opt/", "/var/", "/usr/", "/app/" }) {
				of_a_service = of_a_service || above.begins_with(start);
			}
			of_a_service = of_a_service && !above.contains("/users/") && !above.contains("/home/");
			_add_known_name(home.get_file(), "<user>", of_a_service);
		}
	}
	for (const char *key : { "USERNAME", "USER", "LOGNAME" }) {
		_add_known_name(os->get_environment(key), "<user>");
	}
	for (const char *key : { "COMPUTERNAME", "HOSTNAME", "USERDOMAIN" }) {
		_add_known_name(os->get_environment(key), "<computer>");
	}
#ifdef UNIX_ENABLED
	char host[256] = {};
	if (gethostname(host, sizeof(host) - 1) == 0) {
		_add_known_name(String::utf8(host), "<computer>");
		_add_known_name(String::utf8(host).get_slicec('.', 0), "<computer>");
	}
#endif
}

static bool _is_letter_or_digit(char32_t p_char) {
	return is_ascii_alphanumeric_char(p_char) || String::char_lowercase(p_char) != String::char_uppercase(p_char);
}

static bool _is_slash(char32_t p_char) {
	return p_char == '/' || p_char == '\\';
}

// Keeps the folders above the home folder, as the rule for "Users" does.
static String _replace_home(const String &p_text, const String &p_home) {
	const int last = p_home.rfind_char('/') + 1;
	String out;
	int copied = 0;
	for (int start = 0; start < p_text.length(); start++) {
		int at = start;
		int name_at = start;
		bool same = true;
		for (int i = 0; i < p_home.length() && same; i++) {
			if (i == last) {
				name_at = at;
			}
			same = at < p_text.length() && (p_home[i] == '/' ? _is_slash(p_text[at]) : String::char_lowercase(p_text[at]) == String::char_lowercase(p_home[i]));
			at++;
			// A path in JSON has every backslash twice.
			while (same && p_home[i] == '/' && at < p_text.length() && _is_slash(p_text[at])) {
				at++;
			}
		}
		if (!same || (at < p_text.length() && _is_letter_or_digit(p_text[at]))) {
			continue;
		}
		out += p_text.substr(copied, name_at - copied) + "<user>";
		copied = at;
		start = at - 1;
	}
	return copied == 0 ? p_text : out + p_text.substr(copied);
}

// Whether the name from p_at to p_end stands next to a slash. A path inside the project
// holds only what the developer called it.
static bool _is_in_path(const String &p_text, int p_at, int p_end) {
	if (!(p_at > 0 && _is_slash(p_text[p_at - 1])) && !(p_end < p_text.length() && _is_slash(p_text[p_end]))) {
		return false;
	}
	int start = p_at;
	while (start > 0 && p_at - start < 1024 && !is_whitespace(p_text[start - 1]) && p_text[start - 1] != '"' && p_text[start - 1] != '\'' && p_text[start - 1] != '(' && p_text[start - 1] != '[' && p_text[start - 1] != ',' && p_text[start - 1] != ';') {
		start--;
	}
	return p_text.substr(start, 6) != "res://";
}

static String _replace_name(const String &p_text, const KnownName &p_known) {
	const int length = p_known.name.length();
	String out;
	int copied = 0;
	for (int at = p_text.findn(p_known.name); at >= 0; at = p_text.findn(p_known.name, at + 1)) {
		// Only the whole word: "sam" stays in "sample".
		if (at < copied || (at > 0 && _is_letter_or_digit(p_text[at - 1])) || (at + length < p_text.length() && _is_letter_or_digit(p_text[at + length]))) {
			continue;
		}
		if (p_known.only_in_paths && !_is_in_path(p_text, at, at + length)) {
			continue;
		}
		out += p_text.substr(copied, at - copied) + p_known.replacement;
		copied = at + length;
	}
	return copied == 0 ? p_text : out + p_text.substr(copied);
}
#else
void free_redact_rules() {}
#endif

static bool _redact(String &r_text) {
#ifdef MODULE_REGEX_ENABLED
	LocalVector<Ref<RegEx>> compiled;
	LocalVector<String> homes;
	LocalVector<KnownName> names;
	{
		// Only the list is shared. A long log must not hold up the main thread.
		MutexLock lock(redact_mutex);
		if (redact_compiled.is_empty()) {
			for (const RedactRule &rule : redact_rules) {
				Ref<RegEx> regex = RegEx::create_from_string(rule.pattern);
				if (regex.is_null() || !regex->is_valid()) {
					redact_compiled.reset();
					return false;
				}
				redact_compiled.push_back(regex);
			}
			_read_known_names();
		}
		compiled = redact_compiled;
		homes = known_homes;
		names = known_names;
	}
	for (const String &home : homes) {
		r_text = _replace_home(r_text, home);
	}
	for (uint32_t i = 0; i < compiled.size(); i++) {
		r_text = compiled[i]->sub(r_text, redact_rules[i].replacement, true);
	}
	// Last, so that a name in an email address or a token goes with all of it.
	for (const KnownName &known : names) {
		r_text = _replace_name(r_text, known);
	}
	return true;
#else
	// A stripped template has no rules, so callers drop the text.
	return false;
#endif
}

String redact_text(const String &p_text) {
	String text = p_text;
	// Never keep or send unfiltered content.
	return p_text.is_empty() || _redact(text) ? text : String("<redacted>");
}

static bool _is_secret_key(const String &p_key) {
	static const char *const secret_keys[] = { "password", "passwd", "secret", "token", "authorization", "cookie", "webhook", "apikey", "accesskey", "privatekey", "credential", "otp", "usercode", "lobbycode", "joincode" };
	const String key = p_key.to_lower().remove_chars("_-");
	for (const char *secret : secret_keys) {
		if (key.contains(secret)) {
			return true;
		}
	}
	return false;
}

String redact_field(const String &p_name, const String &p_value) {
	if (p_value.is_empty()) {
		return String();
	}
	if (_is_secret_key(p_name)) {
		return "<redacted>";
	}
	// The rules see the name as well: the value of "driver_version" is no IP address.
	const String prefix = p_name + "=";
	const String text = redact_text(prefix + p_value);
	return text.begins_with(prefix) ? text.substr(prefix.length()) : redact_text(p_value);
}

Variant redact_value(const Variant &p_value, int p_depth) {
	if (p_depth > 32) {
		return Variant();
	}
	switch (p_value.get_type()) {
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return redact_text(p_value.operator String());
		case Variant::DICTIONARY: {
			const Dictionary from = p_value;
			Dictionary to;
			for (int i = 0; i < from.size(); i++) {
				const String key = from.get_key_at_index(i).operator String();
				const Variant value = from.get_value_at_index(i);
				if (value.is_string()) {
					to[redact_text(key)] = redact_field(key, value.operator String());
				} else if (_is_secret_key(key) && (value.is_array() || value.get_type() == Variant::DICTIONARY)) {
					to[redact_text(key)] = "<redacted>";
				} else {
					to[redact_text(key)] = redact_value(value, p_depth + 1);
				}
			}
			return to;
		}
		case Variant::ARRAY:
		case Variant::PACKED_STRING_ARRAY: {
			const Array from = p_value;
			Array to;
			for (const Variant &item : from) {
				to.push_back(redact_value(item, p_depth + 1));
			}
			return to;
		}
		default:
			return p_value;
	}
}

Vector<uint8_t> redact_log(const Vector<uint8_t> &p_data) {
	if (p_data.is_empty()) {
		return {};
	}
	String text = String::utf8(reinterpret_cast<const char *>(p_data.ptr()), p_data.size());
	if (!_redact(text)) {
		return {}; // Never upload unfiltered content.
	}
	return text.to_utf8_buffer();
}

Vector<uint8_t> read_log_tail(const String &p_path, int p_tail_kb) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (f.is_null()) {
		return Vector<uint8_t>();
	}
	const int64_t cap = MAX((int64_t)p_tail_kb, 1) * 1024;
	const int64_t len = f->get_length();
	const int64_t start = len > cap ? (len - cap) : 0;
	f->seek(start);
	Vector<uint8_t> data;
	data.resize(len - start);
	if (!data.is_empty()) {
		f->get_buffer(data.ptrw(), data.size());
	}
	return data;
}

bool sidecar_sha256_matches(const String &p_path, const String &p_expected_sha256) {
	const String expected = p_expected_sha256.strip_edges().to_lower();
	if (expected.is_empty()) {
		return true;
	}
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return false;
	}
	return FileAccess::get_sha256(p_path).to_lower() == expected;
}

} //namespace CrashReporterUtil
