/**************************************************************************/
/*  ai_interaction_log.h                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/variant/callable.h"
#include "core/variant/type_info.h"

// JSONL logger for the external collect -> curate -> fine-tune -> redeploy loop. Every string field passes through
// the optional redactor before it is written. Files rotate to <name>_NNN.<ext> once max_file_bytes is reached.
class AIInteractionLog : public RefCounted {
	GDCLASS(AIInteractionLog, RefCounted);

public:
	enum LogFormat {
		LOG_FORMAT_CHATML_JSONL = 0,
		LOG_FORMAT_ALPACA_JSONL = 1,
	};

private:
	mutable Mutex mutex;
	Ref<FileAccess> file;
	String base_path;
	LogFormat format = LOG_FORMAT_CHATML_JSONL;
	int64_t max_file_bytes = 50 * 1024 * 1024;
	int rotation_index = 0;
	int64_t entries_written = 0;
	int64_t sequence = 0;
	Callable redactor;
	String last_error;

	Variant _redact_variant(const Variant &p_value) const;
	Error _open_locked(bool p_append);
	Error _write_record_locked(const Dictionary &p_record, String &r_id_out);
	void _rotate_if_needed_locked();
	String _make_id_locked();

protected:
	static void _bind_methods();

public:
	Error open(const String &p_path, LogFormat p_format = LOG_FORMAT_CHATML_JSONL, bool p_append = true);
	void close();
	bool is_open() const;
	void flush();
	String get_path() const;
	LogFormat get_format() const;
	int64_t get_entries_written() const;
	String get_last_error() const;

	String log_interaction(const String &p_system_prompt, const String &p_context, const String &p_user_input, const String &p_assistant_output, const Dictionary &p_metadata = Dictionary());
	String log_preference(const String &p_prompt, const String &p_chosen, const String &p_rejected, const Dictionary &p_metadata = Dictionary());
	Error log_feedback(const String &p_interaction_id, int p_rating, const String &p_correction = "", const String &p_notes = "");

	void set_max_file_bytes(int64_t p_bytes);
	int64_t get_max_file_bytes() const;
	void set_redactor(const Callable &p_fn);

	AIInteractionLog();
	~AIInteractionLog();
};

VARIANT_ENUM_CAST(AIInteractionLog::LogFormat);
