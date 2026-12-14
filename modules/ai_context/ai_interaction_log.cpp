/**************************************************************************/
/*  ai_interaction_log.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_interaction_log.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/time.h"

void AIInteractionLog::_bind_methods() {
	BIND_ENUM_CONSTANT(LOG_FORMAT_CHATML_JSONL);
	BIND_ENUM_CONSTANT(LOG_FORMAT_ALPACA_JSONL);

	ClassDB::bind_method(D_METHOD("open", "path", "format", "append"), &AIInteractionLog::open, DEFVAL(LOG_FORMAT_CHATML_JSONL), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("close"), &AIInteractionLog::close);
	ClassDB::bind_method(D_METHOD("is_open"), &AIInteractionLog::is_open);
	ClassDB::bind_method(D_METHOD("flush"), &AIInteractionLog::flush);
	ClassDB::bind_method(D_METHOD("get_path"), &AIInteractionLog::get_path);
	ClassDB::bind_method(D_METHOD("get_format"), &AIInteractionLog::get_format);
	ClassDB::bind_method(D_METHOD("get_entries_written"), &AIInteractionLog::get_entries_written);
	ClassDB::bind_method(D_METHOD("get_last_error"), &AIInteractionLog::get_last_error);

	ClassDB::bind_method(D_METHOD("log_interaction", "system_prompt", "context", "user_input", "assistant_output", "metadata"), &AIInteractionLog::log_interaction, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("log_preference", "prompt", "chosen", "rejected", "metadata"), &AIInteractionLog::log_preference, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("log_feedback", "interaction_id", "rating", "correction", "notes"), &AIInteractionLog::log_feedback, DEFVAL(""), DEFVAL(""));

	ClassDB::bind_method(D_METHOD("set_max_file_bytes", "bytes"), &AIInteractionLog::set_max_file_bytes);
	ClassDB::bind_method(D_METHOD("get_max_file_bytes"), &AIInteractionLog::get_max_file_bytes);
	ClassDB::bind_method(D_METHOD("set_redactor", "fn"), &AIInteractionLog::set_redactor);
}

Variant AIInteractionLog::_redact_variant(const Variant &p_value) const {
	switch (p_value.get_type()) {
		case Variant::STRING: {
			if (redactor.is_valid()) {
				Variant r = redactor.call(p_value);
				if (r.get_type() == Variant::STRING) {
					return r;
				}
			}
			return p_value;
		}
		case Variant::DICTIONARY: {
			Dictionary src = p_value;
			Dictionary out;
			Array keys = src.keys();
			for (int i = 0; i < keys.size(); i++) {
				out[keys[i]] = _redact_variant(src[keys[i]]);
			}
			return out;
		}
		case Variant::ARRAY: {
			Array src = p_value;
			Array out;
			for (int i = 0; i < src.size(); i++) {
				out.push_back(_redact_variant(src[i]));
			}
			return out;
		}
		default:
			return p_value;
	}
}

Error AIInteractionLog::open(const String &p_path, LogFormat p_format, bool p_append) {
	MutexLock lock(mutex);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_INVALID_PARAMETER, "Log path must not be empty.");
	if (file.is_valid()) {
		file.unref();
	}
	base_path = p_path;
	format = p_format;
	rotation_index = 0;
	entries_written = 0;
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	return _open_locked(p_append);
}

Error AIInteractionLog::_open_locked(bool p_append) {
	if (p_append && FileAccess::exists(base_path)) {
		file = FileAccess::open(base_path, FileAccess::READ_WRITE);
		if (file.is_valid()) {
			file->seek_end();
		}
	} else {
		file = FileAccess::open(base_path, FileAccess::WRITE);
	}
	if (file.is_null()) {
		last_error = "Cannot open interaction log: " + base_path;
		return ERR_FILE_CANT_OPEN;
	}
	return OK;
}

void AIInteractionLog::close() {
	MutexLock lock(mutex);
	file.unref();
}

bool AIInteractionLog::is_open() const {
	MutexLock lock(mutex);
	return file.is_valid();
}

void AIInteractionLog::flush() {
	MutexLock lock(mutex);
	if (file.is_valid()) {
		file->flush();
	}
}

String AIInteractionLog::get_path() const {
	MutexLock lock(mutex);
	return base_path;
}

AIInteractionLog::LogFormat AIInteractionLog::get_format() const {
	MutexLock lock(mutex);
	return format;
}

int64_t AIInteractionLog::get_entries_written() const {
	MutexLock lock(mutex);
	return entries_written;
}

String AIInteractionLog::get_last_error() const {
	MutexLock lock(mutex);
	return last_error;
}

String AIInteractionLog::_make_id_locked() {
	sequence++;
	const int64_t ts = (int64_t)Time::get_singleton()->get_unix_time_from_system();
	return "ix_" + String::num_int64(ts) + "_" + String::num_int64(sequence).pad_zeros(6);
}

void AIInteractionLog::_rotate_if_needed_locked() {
	if (file.is_null() || max_file_bytes <= 0 || file->get_position() < (uint64_t)max_file_bytes) {
		return;
	}
	file.unref();

	const String stem = base_path.get_basename();
	const String ext = base_path.get_extension();
	rotation_index++;
	String rotated = stem + "_" + String::num_int64(rotation_index).pad_zeros(3);
	if (!ext.is_empty()) {
		rotated += "." + ext;
	}
	DirAccess::rename_absolute(base_path, rotated);
	_open_locked(false);
}

Error AIInteractionLog::_write_record_locked(const Dictionary &p_record, String &r_id_out) {
	if (file.is_null()) {
		last_error = "Interaction log is not open.";
		return ERR_FILE_NOT_FOUND;
	}
	_rotate_if_needed_locked();
	if (file.is_null()) {
		return ERR_FILE_CANT_OPEN;
	}
	Dictionary redacted = _redact_variant(p_record);
	file->store_line(JSON::stringify(redacted, "", true));
	entries_written++;
	r_id_out = String(p_record.get("id", ""));
	return OK;
}

String AIInteractionLog::log_interaction(const String &p_system_prompt, const String &p_context, const String &p_user_input, const String &p_assistant_output, const Dictionary &p_metadata) {
	MutexLock lock(mutex);
	const String id = _make_id_locked();
	const int64_t ts = (int64_t)Time::get_singleton()->get_unix_time_from_system();

	Dictionary record;
	record["id"] = id;
	record["timestamp"] = ts;
	record["metadata"] = p_metadata;

	if (format == LOG_FORMAT_ALPACA_JSONL) {
		record["instruction"] = p_user_input;
		record["input"] = p_context;
		record["output"] = p_assistant_output;
		Dictionary meta = p_metadata.duplicate();
		meta["system_prompt"] = p_system_prompt;
		record["metadata"] = meta;
	} else {
		Array messages;
		if (!p_system_prompt.is_empty()) {
			Dictionary m;
			m["role"] = "system";
			m["content"] = p_system_prompt;
			messages.push_back(m);
		}
		if (!p_context.is_empty()) {
			Dictionary m;
			m["role"] = "system";
			m["content"] = p_context;
			messages.push_back(m);
		}
		Dictionary u;
		u["role"] = "user";
		u["content"] = p_user_input;
		messages.push_back(u);
		Dictionary a;
		a["role"] = "assistant";
		a["content"] = p_assistant_output;
		messages.push_back(a);
		record["messages"] = messages;
	}

	String written_id;
	if (_write_record_locked(record, written_id) != OK) {
		return String();
	}
	return written_id;
}

String AIInteractionLog::log_preference(const String &p_prompt, const String &p_chosen, const String &p_rejected, const Dictionary &p_metadata) {
	MutexLock lock(mutex);
	Dictionary record;
	record["id"] = _make_id_locked();
	record["timestamp"] = (int64_t)Time::get_singleton()->get_unix_time_from_system();
	record["type"] = "preference";
	record["prompt"] = p_prompt;
	record["chosen"] = p_chosen;
	record["rejected"] = p_rejected;
	record["metadata"] = p_metadata;

	String written_id;
	if (_write_record_locked(record, written_id) != OK) {
		return String();
	}
	return written_id;
}

Error AIInteractionLog::log_feedback(const String &p_interaction_id, int p_rating, const String &p_correction, const String &p_notes) {
	MutexLock lock(mutex);
	ERR_FAIL_COND_V_MSG(p_interaction_id.is_empty(), ERR_INVALID_PARAMETER, "interaction_id must not be empty.");

	Dictionary record;
	record["id"] = _make_id_locked();
	record["timestamp"] = (int64_t)Time::get_singleton()->get_unix_time_from_system();
	record["type"] = "feedback";
	record["interaction_id"] = p_interaction_id;
	record["rating"] = p_rating;
	record["correction"] = p_correction;
	record["notes"] = p_notes;

	String written_id;
	return _write_record_locked(record, written_id);
}

void AIInteractionLog::set_max_file_bytes(int64_t p_bytes) {
	MutexLock lock(mutex);
	max_file_bytes = MAX((int64_t)0, p_bytes);
}

int64_t AIInteractionLog::get_max_file_bytes() const {
	MutexLock lock(mutex);
	return max_file_bytes;
}

void AIInteractionLog::set_redactor(const Callable &p_fn) {
	MutexLock lock(mutex);
	redactor = p_fn;
}

AIInteractionLog::AIInteractionLog() {
	if (ProjectSettings::get_singleton()) {
		const int64_t mb = (int64_t)(double)GLOBAL_GET("ai_context/logging/max_file_size_mb");
		max_file_bytes = MAX((int64_t)0, mb) * 1024 * 1024;
	}
}

AIInteractionLog::~AIInteractionLog() {
	MutexLock lock(mutex);
	file.unref();
}
