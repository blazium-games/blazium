/**************************************************************************/
/*  llama_cpp_api_loader.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "llama_cpp_api_loader.h"

#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/templates/hash_map.h"

namespace {

std::atomic<bool> g_verbose_logging{ false };

// Upper bound for header inspection. PE/ELF/Mach-O headers live well inside the first 64 KiB.
constexpr int64_t HEADER_READ_LIMIT = 65536;

uint16_t read_u16_le(const uint8_t *p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t read_u32_le(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t read_u64_le(const uint8_t *p) {
	return (uint64_t)read_u32_le(p) | ((uint64_t)read_u32_le(p + 4) << 32);
}

bool check_pe_header(const PackedByteArray &p_buf, bool p_check_host_arch, String &r_error) {
	if (p_buf.size() < 64) {
		r_error = "File too small to be a valid PE/DLL binary.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	if (d[0] != 'M' || d[1] != 'Z') {
		r_error = "Invalid PE header (missing MZ magic).";
		return false;
	}
	uint32_t pe_offset = read_u32_le(d + 0x3C);
	if ((int64_t)pe_offset + 6 > p_buf.size()) {
		r_error = "Corrupt PE header offset.";
		return false;
	}
	if (d[pe_offset] != 'P' || d[pe_offset + 1] != 'E' || d[pe_offset + 2] != 0 || d[pe_offset + 3] != 0) {
		r_error = "Invalid PE signature.";
		return false;
	}
	uint16_t machine = read_u16_le(d + pe_offset + 4);
	if (machine != 0x8664 && machine != 0xAA64 && machine != 0x014c) {
		r_error = vformat("Unsupported PE machine architecture: 0x%04x.", machine);
		return false;
	}
	if (p_check_host_arch) {
#if defined(__x86_64__) || defined(_M_X64)
		if (machine != 0x8664) {
			r_error = vformat("PE architecture mismatch: expected x86_64 (0x8664), found 0x%04x.", machine);
			return false;
		}
#elif defined(__aarch64__) || defined(_M_ARM64)
		if (machine != 0xAA64) {
			r_error = vformat("PE architecture mismatch: expected arm64 (0xAA64), found 0x%04x.", machine);
			return false;
		}
#elif defined(__i386__) || defined(_M_IX86)
		if (machine != 0x014c) {
			r_error = vformat("PE architecture mismatch: expected x86 (0x014c), found 0x%04x.", machine);
			return false;
		}
#endif
	}
	return true;
}

bool check_elf_header(const PackedByteArray &p_buf, bool p_check_host_arch, String &r_error) {
	if (p_buf.size() < 20) {
		r_error = "File too small to be a valid ELF shared library.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	if (d[0] != 0x7F || d[1] != 'E' || d[2] != 'L' || d[3] != 'F') {
		r_error = "Invalid ELF header magic.";
		return false;
	}
	uint8_t elf_class = d[4]; // 1 = 32-bit, 2 = 64-bit
	uint16_t machine = read_u16_le(d + 18);
	if (p_check_host_arch) {
#if defined(__x86_64__) || defined(_M_X64)
		if (elf_class != 2 || machine != 62) {
			r_error = vformat("ELF architecture mismatch: expected 64-bit x86_64, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__aarch64__) || defined(_M_ARM64)
		if (elf_class != 2 || machine != 183) {
			r_error = vformat("ELF architecture mismatch: expected 64-bit aarch64, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__arm__)
		if (elf_class != 1 || machine != 40) {
			r_error = vformat("ELF architecture mismatch: expected 32-bit arm, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__i386__)
		if (elf_class != 1 || machine != 3) {
			r_error = vformat("ELF architecture mismatch: expected 32-bit x86, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#else
		(void)elf_class;
		(void)machine;
#endif
	}
	return true;
}

bool check_macho_header(const PackedByteArray &p_buf, String &r_error) {
	if (p_buf.size() < 4) {
		r_error = "File too small to be a valid Mach-O dylib.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	uint32_t magic = read_u32_le(d);
	// MH_MAGIC_64, MH_CIGAM_64, FAT_MAGIC, FAT_CIGAM, FAT_MAGIC_64, FAT_CIGAM_64
	if (magic != 0xfeedfacf && magic != 0xcffaedfe && magic != 0xcafebabe && magic != 0xbebafeca && magic != 0xcafebabf && magic != 0xbfbafeca) {
		r_error = vformat("Invalid Mach-O header magic: 0x%08x.", magic);
		return false;
	}
	return true;
}

bool check_binary_for_platform(const PackedByteArray &p_buf, const String &p_platform, bool p_check_host_arch, String &r_error) {
	if (p_platform == "windows") {
		return check_pe_header(p_buf, p_check_host_arch, r_error);
	}
	if (p_platform == "macos" || p_platform == "ios") {
		return check_macho_header(p_buf, r_error);
	}
	return check_elf_header(p_buf, p_check_host_arch, r_error);
}

bool is_all_digits(const String &p_str) {
	if (p_str.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_str.length(); i++) {
		char32_t c = p_str[i];
		if (c < '0' || c > '9') {
			return false;
		}
	}
	return true;
}

// Verifies every file in p_files against a "llama-cpp.sha256" manifest placed next to them.
bool verify_sha256_manifest(const String &p_dir, const Vector<String> &p_files, Array &r_errors) {
	String manifest_path = p_dir.path_join("llama-cpp.sha256");
	if (!FileAccess::exists(manifest_path)) {
		r_errors.push_back(vformat("SHA-256 verification enabled but manifest not found: %s", manifest_path));
		return false;
	}
	String content = FileAccess::get_file_as_string(manifest_path);
	if (content.is_empty()) {
		r_errors.push_back(vformat("SHA-256 manifest is empty: %s", manifest_path));
		return false;
	}

	HashMap<String, String> expected;
	Vector<String> lines = content.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i].strip_edges();
		if (line.is_empty() || line.begins_with("#")) {
			continue;
		}
		int sp = line.find(" ");
		if (sp <= 0) {
			continue;
		}
		String hash = line.substr(0, sp).strip_edges().to_lower();
		String fname = line.substr(sp + 1).strip_edges();
		if (fname.begins_with("*")) {
			fname = fname.substr(1);
		}
		fname = fname.get_file();
		if (hash.length() == 64 && !fname.is_empty()) {
			expected[fname] = hash;
		}
	}

	bool all_ok = true;
	for (int i = 0; i < p_files.size(); i++) {
		const String &full_path = p_files[i];
		String fname = full_path.get_file();
		if (!expected.has(fname)) {
			r_errors.push_back(vformat("Missing SHA-256 entry in manifest for: %s", fname));
			all_ok = false;
			continue;
		}
		String actual = FileAccess::get_sha256(full_path).to_lower();
		if (actual != expected[fname]) {
			r_errors.push_back(vformat("SHA-256 mismatch for %s (expected %s, got %s).", fname, expected[fname], actual));
			all_ok = false;
		}
	}
	return all_ok;
}

// Lookup used by symbol probing. Checks the primary library first, then its companions.
void *probe_symbol(void *p_llama, void *p_ggml, void *p_ggml_base, const String &p_name) {
	void *handles[3] = { p_llama, p_ggml, p_ggml_base };
	for (void *h : handles) {
		if (!h) {
			continue;
		}
		void *sym = nullptr;
		Error e = OS::get_singleton()->get_dynamic_library_symbol_handle(h, p_name, sym, true);
		if (e == OK && sym) {
			return sym;
		}
	}
	return nullptr;
}

void llama_cpp_log_callback(enum ggml_log_level p_level, const char *p_text, void *p_user_data) {
	(void)p_user_data;
	if (!p_text) {
		return;
	}
	String msg = String::utf8(p_text).strip_edges();
	if (msg.is_empty()) {
		return;
	}
	switch (p_level) {
		case GGML_LOG_LEVEL_ERROR:
			ERR_PRINT("llama: " + msg);
			break;
		case GGML_LOG_LEVEL_WARN:
			WARN_PRINT("llama: " + msg);
			break;
		default:
			if (g_verbose_logging.load()) {
				print_verbose("llama: " + msg);
			}
			break;
	}
}

} // namespace

// The function table is declared with the exact upstream prototypes. Upstream marks some entry points
// (llama_decode) as deprecated; the module keeps using them until the replacement API is stable.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif

#ifdef LLAMA_CPP_STATIC_LINK
#define LLAMA_CPP_RESOLVE_FN(p_group, p_name) fn.p_name = &p_name;
#else
#define LLAMA_CPP_RESOLVE_FN(p_group, p_name) \
	{ \
		void *sym_ = _lookup_symbol(#p_name); \
		if (sym_) { \
			fn.p_name = reinterpret_cast<decltype(fn.p_name)>(sym_); \
		} else { \
			missing.push_back(String(#p_group) + ":" + #p_name); \
		} \
	}
#endif

#define LLAMA_CPP_PROBE_FN(p_group, p_name) \
	{ \
		if (!probe_symbol(h_llama, h_ggml, h_ggml_base, #p_name)) { \
			probe_missing.push_back(String(#p_group) + ":" + #p_name); \
			capabilities[#p_group] = false; \
		} \
	}

#define LLAMA_CPP_INIT_CAP(p_group, p_name) capabilities[#p_group] = true;

LlamaCppAPILoader &LlamaCppAPILoader::get() {
	static LlamaCppAPILoader instance;
	return instance;
}

String LlamaCppAPILoader::host_platform_id() {
#if defined(WINDOWS_ENABLED)
	return "windows";
#elif defined(MACOS_ENABLED)
	return "macos";
#elif defined(ANDROID_ENABLED)
	return "android";
#elif defined(IOS_ENABLED)
	return "ios";
#else
	return "linuxbsd";
#endif
}

String LlamaCppAPILoader::primary_lib_stem() {
	return "llama";
}

String LlamaCppAPILoader::ggml_stem() {
	return "ggml";
}

String LlamaCppAPILoader::ggml_base_stem() {
	return "ggml-base";
}

String LlamaCppAPILoader::resolve_path(const String &p_path) {
	if (p_path.is_empty()) {
		return String();
	}
	if ((p_path.begins_with("res://") || p_path.begins_with("user://")) && ProjectSettings::get_singleton()) {
		return ProjectSettings::get_singleton()->globalize_path(p_path);
	}
	return p_path;
}

Vector<String> LlamaCppAPILoader::get_default_search_dirs() {
	Vector<String> dirs;
	if (OS::get_singleton()) {
		String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
		if (!exe_dir.is_empty()) {
			dirs.push_back(exe_dir);
		}
	}
	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("llama_cpp/runtime/bin_dir")) {
			String cfg = resolve_path(ProjectSettings::get_singleton()->get("llama_cpp/runtime/bin_dir"));
			if (!cfg.is_empty() && !dirs.has(cfg)) {
				dirs.push_back(cfg);
			}
		}
		String res_bin = resolve_path("res://llama_cpp/bin");
		if (!res_bin.is_empty() && !dirs.has(res_bin)) {
			dirs.push_back(res_bin);
		}
		String user_bin = resolve_path("user://llama_cpp/bin");
		if (!user_bin.is_empty() && !dirs.has(user_bin)) {
			dirs.push_back(user_bin);
		}
	}
	return dirs;
}

String LlamaCppAPILoader::find_library_in_dir(const String &p_dir, const String &p_stem) {
	if (p_dir.is_empty() || !DirAccess::exists(p_dir)) {
		return String();
	}
#if defined(WINDOWS_ENABLED)
	String exact = p_dir.path_join(p_stem + ".dll");
	return FileAccess::exists(exact) ? exact : String();
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	String exact = p_dir.path_join(String("lib") + p_stem + ".dylib");
	if (FileAccess::exists(exact)) {
		return exact;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return String();
	}
	String prefix = String("lib") + p_stem + ".";
	String found;
	da->list_dir_begin();
	String f = da->get_next();
	while (!f.is_empty()) {
		if (!da->current_is_dir() && f.begins_with(prefix) && f.ends_with(".dylib")) {
			found = f;
			break;
		}
		f = da->get_next();
	}
	da->list_dir_end();
	return found.is_empty() ? String() : p_dir.path_join(found);
#else
	String exact = p_dir.path_join(String("lib") + p_stem + ".so");
	if (FileAccess::exists(exact)) {
		return exact;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return String();
	}
	String prefix = String("lib") + p_stem + ".so.";
	String found;
	da->list_dir_begin();
	String f = da->get_next();
	while (!f.is_empty()) {
		if (!da->current_is_dir() && f.begins_with(prefix)) {
			found = f;
			break;
		}
		f = da->get_next();
	}
	da->list_dir_end();
	return found.is_empty() ? String() : p_dir.path_join(found);
#endif
}

Vector<String> LlamaCppAPILoader::find_backend_libs_in_dir(const String &p_dir) {
	Vector<String> out;
	if (p_dir.is_empty() || !DirAccess::exists(p_dir)) {
		return out;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return out;
	}
	da->list_dir_begin();
	String f = da->get_next();
	while (!f.is_empty()) {
		if (!da->current_is_dir()) {
#if defined(WINDOWS_ENABLED)
			bool is_backend = f.begins_with("ggml-") && f.ends_with(".dll");
			bool is_base = f.begins_with("ggml-base");
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
			bool is_backend = f.begins_with("libggml-") && f.ends_with(".dylib");
			bool is_base = f.begins_with("libggml-base");
#else
			bool is_backend = f.begins_with("libggml-") && f.find(".so") != -1;
			bool is_base = f.begins_with("libggml-base");
#endif
			if (is_backend && !is_base) {
				out.push_back(p_dir.path_join(f));
			}
		}
		f = da->get_next();
	}
	da->list_dir_end();
	out.sort();
	return out;
}

bool LlamaCppAPILoader::validate_binary_header_for_platform(const String &p_file_path, const String &p_platform, String &r_error, bool p_check_host_arch) {
	Ref<FileAccess> f = FileAccess::open(p_file_path, FileAccess::READ);
	if (f.is_null()) {
		r_error = "Cannot open file for header inspection.";
		return false;
	}
	int64_t length = (int64_t)f->get_length();
	if (length <= 0) {
		r_error = "File is empty.";
		return false;
	}
	int64_t to_read = length < HEADER_READ_LIMIT ? length : HEADER_READ_LIMIT;
	PackedByteArray buf = f->get_buffer(to_read);
	return check_binary_for_platform(buf, p_platform, p_check_host_arch, r_error);
}

Dictionary LlamaCppAPILoader::validate_runtime_dir(const String &p_dir, bool p_check_sha256, bool p_probe_symbols) {
	Dictionary result;
	Array errors;
	Array warnings;
	Array missing_files;
	Array arch_errors;
	Array missing_symbols;
	Array companion_libs;
	Array backend_libs;
	Dictionary capabilities;

	String resolved = resolve_path(p_dir);
	result["resolved_dir"] = resolved;
	result["primary_lib"] = String();
	result["loaded"] = LlamaCppAPILoader::get().is_loaded() && LlamaCppAPILoader::get().get_loaded_dir() == resolved;

	if (resolved.is_empty() || !DirAccess::exists(resolved)) {
		errors.push_back(vformat("Runtime directory does not exist: %s", resolved));
		result["ok"] = false;
		result["errors"] = errors;
		result["warnings"] = warnings;
		result["missing_files"] = missing_files;
		result["arch_errors"] = arch_errors;
		result["missing_symbols"] = missing_symbols;
		result["companion_libs"] = companion_libs;
		result["backend_libs"] = backend_libs;
		result["sha256_checked"] = false;
		result["sha256_ok"] = false;
		result["capabilities"] = capabilities;
		return result;
	}

	String primary = find_library_in_dir(resolved, primary_lib_stem());
	String ggml = find_library_in_dir(resolved, ggml_stem());
	String ggml_base = find_library_in_dir(resolved, ggml_base_stem());
	Vector<String> backends = find_backend_libs_in_dir(resolved);

	result["primary_lib"] = primary;

	if (primary.is_empty()) {
		missing_files.push_back("llama (primary library)");
		errors.push_back(vformat("Missing llama library in '%s'.", resolved));
	}
	if (ggml.is_empty()) {
		missing_files.push_back("ggml (companion library)");
		errors.push_back(vformat("Missing ggml library in '%s'.", resolved));
	}
	if (ggml_base.is_empty()) {
		missing_files.push_back("ggml-base (companion library)");
		errors.push_back(vformat("Missing ggml-base library in '%s'.", resolved));
	}
	if (backends.is_empty()) {
		warnings.push_back("No ggml compute backend library found next to llama. This is only valid when the CPU backend is built into ggml.");
	}

	Vector<String> all_files;
	if (!ggml_base.is_empty()) {
		all_files.push_back(ggml_base);
		companion_libs.push_back(ggml_base.get_file());
	}
	if (!ggml.is_empty()) {
		all_files.push_back(ggml);
		companion_libs.push_back(ggml.get_file());
	}
	if (!primary.is_empty()) {
		all_files.push_back(primary);
	}
	for (int i = 0; i < backends.size(); i++) {
		all_files.push_back(backends[i]);
		backend_libs.push_back(backends[i].get_file());
	}

	String host = host_platform_id();
	for (int i = 0; i < all_files.size(); i++) {
		const String &file = all_files[i];
		Ref<FileAccess> f = FileAccess::open(file, FileAccess::READ);
		if (f.is_null() || f->get_length() == 0) {
			errors.push_back(vformat("Runtime library is empty or unreadable: %s", file.get_file()));
			continue;
		}
		String herr;
		if (!validate_binary_header_for_platform(file, host, herr, true)) {
			arch_errors.push_back(vformat("%s: %s", file.get_file(), herr));
			errors.push_back(vformat("Invalid runtime binary '%s': %s", file.get_file(), herr));
		}
	}

	bool sha_ok = true;
	if (p_check_sha256 && !all_files.is_empty()) {
		sha_ok = verify_sha256_manifest(resolved, all_files, errors);
	}
	result["sha256_checked"] = p_check_sha256;
	result["sha256_ok"] = sha_ok;

	bool probed = false;
	if (p_probe_symbols && missing_files.is_empty() && arch_errors.is_empty() && !primary.is_empty()) {
		probed = true;
		void *h_ggml_base = nullptr;
		void *h_ggml = nullptr;
		void *h_llama = nullptr;
		OS::GDExtensionData data;
		data.also_set_library_path = true;
		bool opened = true;
		if (OS::get_singleton()->open_dynamic_library(ggml_base, h_ggml_base, &data) != OK) {
			opened = false;
		}
		if (opened && OS::get_singleton()->open_dynamic_library(ggml, h_ggml, &data) != OK) {
			opened = false;
		}
		if (opened && OS::get_singleton()->open_dynamic_library(primary, h_llama, &data) != OK) {
			opened = false;
		}

		if (!opened) {
			errors.push_back("Runtime libraries could not be opened for symbol probing (missing dependency or wrong platform binary).");
		} else {
			Vector<String> probe_missing;
			LLAMA_CPP_SYMBOL_TABLE(LLAMA_CPP_INIT_CAP)
			LLAMA_CPP_SYMBOL_TABLE(LLAMA_CPP_PROBE_FN)
			for (int i = 0; i < probe_missing.size(); i++) {
				missing_symbols.push_back(probe_missing[i]);
			}
			if (!probe_missing.is_empty()) {
				errors.push_back(vformat("Runtime is missing %d required symbol(s). It may be an older or mismatched llama build.", probe_missing.size()));
			}
		}

		if (h_llama) {
			OS::get_singleton()->close_dynamic_library(h_llama);
		}
		if (h_ggml) {
			OS::get_singleton()->close_dynamic_library(h_ggml);
		}
		if (h_ggml_base) {
			OS::get_singleton()->close_dynamic_library(h_ggml_base);
		}
	}
	result["symbols_probed"] = probed;

	result["companion_libs"] = companion_libs;
	result["backend_libs"] = backend_libs;
	result["missing_files"] = missing_files;
	result["arch_errors"] = arch_errors;
	result["missing_symbols"] = missing_symbols;
	result["capabilities"] = capabilities;
	result["errors"] = errors;
	result["warnings"] = warnings;
	result["ok"] = errors.is_empty() && sha_ok;
	return result;
}

Dictionary LlamaCppAPILoader::validate_gguf_file(const String &p_path) {
	Dictionary result;
	Array errors;
	Array warnings;

	String resolved = resolve_path(p_path);
	result["resolved_path"] = resolved;
	result["size_bytes"] = (int64_t)0;
	result["gguf_version"] = (int64_t)0;
	result["tensor_count"] = (int64_t)0;
	result["metadata_kv_count"] = (int64_t)0;
	result["split_shards_ok"] = true;
	result["split_count"] = (int64_t)1;

	if (resolved.is_empty()) {
		errors.push_back("Model path is empty.");
	} else if (!FileAccess::exists(resolved)) {
		if (p_path.begins_with("res://")) {
			errors.push_back(vformat("Model file does not exist on disk: '%s'. Files under res:// that are only packed inside an exported .pck cannot be read by native code. Copy the model next to the executable or to user://.", resolved));
		} else {
			errors.push_back(vformat("Model file not found: %s", resolved));
		}
	} else {
		Ref<FileAccess> f = FileAccess::open(resolved, FileAccess::READ);
		if (f.is_null()) {
			errors.push_back(vformat("Cannot open model file (check permissions): %s", resolved));
		} else {
			int64_t size = (int64_t)f->get_length();
			result["size_bytes"] = size;
			if (size == 0) {
				errors.push_back("Model file is empty.");
			} else if (size < 24) {
				errors.push_back("Model file is too small to contain a GGUF header.");
			} else {
				PackedByteArray h = f->get_buffer(24);
				const uint8_t *d = h.ptr();
				if (!(d[0] == 'G' && d[1] == 'G' && d[2] == 'U' && d[3] == 'F')) {
					errors.push_back("Invalid GGUF magic. The file is not a GGUF model.");
				} else {
					uint32_t version = read_u32_le(d + 4);
					uint64_t tensors = read_u64_le(d + 8);
					uint64_t kvs = read_u64_le(d + 16);
					result["gguf_version"] = (int64_t)version;
					result["tensor_count"] = (int64_t)tensors;
					result["metadata_kv_count"] = (int64_t)kvs;
					if (version != 2 && version != 3) {
						errors.push_back(vformat("Unsupported GGUF version %d (expected 2 or 3).", version));
					}
					if (tensors == 0) {
						errors.push_back("GGUF file declares zero tensors.");
					}
					if (kvs == 0) {
						warnings.push_back("GGUF file declares zero metadata key/value pairs.");
					}
				}
			}
		}
	}

	// Split GGUF: "<prefix>-NNNNN-of-MMMMM.gguf". Every sibling shard must exist and carry a GGUF header.
	String fname = resolved.get_file();
	int of = fname.rfind("-of-");
	if (of >= 5 && fname.ends_with(".gguf")) {
		String idx_str = fname.substr(of - 5, 5);
		String total_str = fname.substr(of + 4, 5);
		bool well_formed = is_all_digits(idx_str) && is_all_digits(total_str) && fname.substr(of + 9) == ".gguf";
		if (well_formed) {
			int idx = idx_str.to_int();
			int total = total_str.to_int();
			String prefix = fname.substr(0, of - 5);
			result["split_count"] = (int64_t)total;
			bool split_ok = true;
			if (total < 1 || idx < 1 || idx > total) {
				errors.push_back(vformat("Invalid split shard index %d of %d in '%s'.", idx, total, fname));
				split_ok = false;
			}
			String dir = resolved.get_base_dir();
			for (int i = 1; i <= total && split_ok; i++) {
				String shard = dir.path_join(vformat("%s%05d-of-%05d.gguf", prefix, i, total));
				if (!FileAccess::exists(shard)) {
					errors.push_back(vformat("Missing split shard %d of %d: %s", i, total, shard.get_file()));
					split_ok = false;
					continue;
				}
				Ref<FileAccess> sf = FileAccess::open(shard, FileAccess::READ);
				if (sf.is_null() || sf->get_length() < 8) {
					errors.push_back(vformat("Split shard is empty or unreadable: %s", shard.get_file()));
					split_ok = false;
					continue;
				}
				PackedByteArray sh = sf->get_buffer(4);
				if (sh.size() < 4 || !(sh[0] == 'G' && sh[1] == 'G' && sh[2] == 'U' && sh[3] == 'F')) {
					errors.push_back(vformat("Split shard has an invalid GGUF header: %s", shard.get_file()));
					split_ok = false;
				}
			}
			result["split_shards_ok"] = split_ok;
		}
	}

	result["errors"] = errors;
	result["warnings"] = warnings;
	result["ok"] = errors.is_empty();
	return result;
}

bool LlamaCppAPILoader::_open_library(const String &p_path, void *&r_handle, String &r_error) {
	r_handle = nullptr;
	OS::GDExtensionData data;
	data.also_set_library_path = true;
	Error err = OS::get_singleton()->open_dynamic_library(p_path, r_handle, &data);
	if (err != OK || !r_handle) {
		r_handle = nullptr;
		r_error = vformat("Failed to open '%s' (error %d).", p_path.get_file(), (int)err);
		return false;
	}
	return true;
}

void *LlamaCppAPILoader::_lookup_symbol(const char *p_name) const {
	String name = String::utf8(p_name);
	void *handles[3] = { llama_handle, ggml_handle, ggml_base_handle };
	for (void *h : handles) {
		if (!h) {
			continue;
		}
		void *sym = nullptr;
		Error e = OS::get_singleton()->get_dynamic_library_symbol_handle(h, name, sym, true);
		if (e == OK && sym) {
			return sym;
		}
	}
	return nullptr;
}

void LlamaCppAPILoader::_close_all_handles() {
	if (!OS::get_singleton()) {
		llama_handle = ggml_handle = ggml_base_handle = nullptr;
		return;
	}
	if (llama_handle) {
		OS::get_singleton()->close_dynamic_library(llama_handle);
		llama_handle = nullptr;
	}
	if (ggml_handle) {
		OS::get_singleton()->close_dynamic_library(ggml_handle);
		ggml_handle = nullptr;
	}
	if (ggml_base_handle) {
		OS::get_singleton()->close_dynamic_library(ggml_base_handle);
		ggml_base_handle = nullptr;
	}
}

void LlamaCppAPILoader::_reset_functions() {
	fn = LlamaCppFunctions();
}

Error LlamaCppAPILoader::load(const String &p_path) {
	if (loaded) {
		return OK;
	}
	last_error = String();
	last_warnings.clear();

	bool verify_sha = false;
	bool verbose_cfg = verbose;
	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("llama_cpp/runtime/verify_sha256")) {
			verify_sha = ProjectSettings::get_singleton()->get("llama_cpp/runtime/verify_sha256");
		}
		if (ProjectSettings::get_singleton()->has_setting("llama_cpp/runtime/verbose_logging")) {
			verbose_cfg = ProjectSettings::get_singleton()->get("llama_cpp/runtime/verbose_logging");
		}
	}
	Vector<String> candidates;
	if (!p_path.is_empty()) {
		String resolved = resolve_path(p_path);
		if (DirAccess::exists(resolved)) {
			candidates.push_back(resolved);
		} else if (FileAccess::exists(resolved)) {
			candidates.push_back(resolved.get_base_dir());
		} else {
			last_error = vformat("Llama runtime path does not exist: %s", p_path);
			return ERR_FILE_NOT_FOUND;
		}
	} else {
		candidates = get_default_search_dirs();
	}

	String chosen;
	String aggregate;
	for (int i = 0; i < candidates.size(); i++) {
		const String &dir = candidates[i];
		if (find_library_in_dir(dir, primary_lib_stem()).is_empty()) {
			continue;
		}
		Dictionary v = validate_runtime_dir(dir, verify_sha, false);
		if (!(bool)v["ok"]) {
			Array errs = v["errors"];
			String joined;
			for (int e = 0; e < errs.size(); e++) {
				joined += String(errs[e]) + " ";
			}
			aggregate += vformat("[%s] %s ", dir, joined.strip_edges());
			continue;
		}
		chosen = dir;
		Array warns = v["warnings"];
		for (int w = 0; w < warns.size(); w++) {
			last_warnings.push_back(String(warns[w]));
		}
		break;
	}

	if (chosen.is_empty()) {
		if (aggregate.is_empty()) {
			String searched;
			for (int i = 0; i < candidates.size(); i++) {
				searched += "'" + candidates[i] + "' ";
			}
			last_error = "No llama runtime found. Searched: " + searched.strip_edges() + ". Place llama and ggml shared libraries next to the executable or set llama_cpp/runtime/bin_dir.";
			return ERR_FILE_NOT_FOUND;
		}
		last_error = "Llama runtime found but invalid. " + aggregate.strip_edges();
		return ERR_INVALID_DATA;
	}

	String primary = find_library_in_dir(chosen, primary_lib_stem());
	String ggml = find_library_in_dir(chosen, ggml_stem());
	String ggml_base = find_library_in_dir(chosen, ggml_base_stem());

	String err;
	// Dependency order: ggml-base -> ggml -> llama. Companions must be resident before llama imports them.
	if (!_open_library(ggml_base, ggml_base_handle, err)) {
		last_error = err;
		_close_all_handles();
		return ERR_CANT_OPEN;
	}
	if (!_open_library(ggml, ggml_handle, err)) {
		last_error = err;
		_close_all_handles();
		return ERR_CANT_OPEN;
	}
	if (!_open_library(primary, llama_handle, err)) {
		last_error = err;
		_close_all_handles();
		return ERR_CANT_OPEN;
	}

	Vector<String> missing;
	LLAMA_CPP_SYMBOL_TABLE(LLAMA_CPP_RESOLVE_FN)
	if (!missing.is_empty()) {
		String list;
		for (int i = 0; i < missing.size(); i++) {
			list += missing[i] + (i + 1 < missing.size() ? ", " : "");
		}
		last_error = "Runtime at '" + chosen + "' is missing required symbol(s): " + list + ". It may be an older or mismatched llama build.";
		_reset_functions();
		_close_all_handles();
		return ERR_CANT_RESOLVE;
	}

	verbose = verbose_cfg;
	g_verbose_logging.store(verbose_cfg);
	fn.llama_log_set(llama_cpp_log_callback, nullptr);
	fn.llama_backend_init();

	CharString dir_utf8 = chosen.utf8();
	fn.ggml_backend_load_all_from_path(dir_utf8.get_data());
	if (fn.ggml_backend_dev_count() == 0) {
		last_warnings.push_back("No ggml backend devices were registered after loading the runtime. Inference will fail until a backend library is available.");
	}

	loaded = true;
	loaded_dir = chosen;
	loaded_path = primary;
	return OK;
}

Error LlamaCppAPILoader::unload() {
	if (!loaded) {
		_close_all_handles();
		_reset_functions();
		return OK;
	}
	int32_t instances = active_instances.load();
	if (instances > 0) {
		last_error = vformat("Cannot unload llama runtime while %d instance(s) still hold native handles.", instances);
		return ERR_BUSY;
	}
	fn.llama_backend_free();
	_reset_functions();
	_close_all_handles();
	loaded = false;
	loaded_path = String();
	loaded_dir = String();
	return OK;
}

bool LlamaCppAPILoader::is_loaded() const {
	return loaded;
}

String LlamaCppAPILoader::get_loaded_path() const {
	return loaded_path;
}

String LlamaCppAPILoader::get_loaded_dir() const {
	return loaded_dir;
}

String LlamaCppAPILoader::get_last_error() const {
	return last_error;
}

Vector<String> LlamaCppAPILoader::get_last_warnings() const {
	return last_warnings;
}

const LlamaCppFunctions &LlamaCppAPILoader::api() const {
	return fn;
}

void LlamaCppAPILoader::retain_instance() {
	active_instances.fetch_add(1);
}

void LlamaCppAPILoader::release_instance() {
	active_instances.fetch_sub(1);
}

int32_t LlamaCppAPILoader::get_active_instance_count() const {
	return active_instances.load();
}

void LlamaCppAPILoader::set_verbose_logging(bool p_enabled) {
	verbose = p_enabled;
	g_verbose_logging.store(p_enabled);
}

bool LlamaCppAPILoader::is_verbose_logging() const {
	return verbose;
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#undef LLAMA_CPP_RESOLVE_FN
#undef LLAMA_CPP_PROBE_FN
#undef LLAMA_CPP_INIT_CAP
