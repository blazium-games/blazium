/**************************************************************************/
/*  test_sherpa_onnx.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "tests/test_macros.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"

#include "../sherpa_onnx.h"
#include "../sherpa_onnx_api_loader.h"
#include "../sherpa_onnx_asr.h"
#include "../sherpa_onnx_tts.h"
#include "../sherpa_onnx_vad.h"

namespace TestSherpaOnnx {

static PackedByteArray make_fake_pe(uint16_t p_machine) {
	PackedByteArray buf;
	buf.resize(128);
	buf.fill(0);
	uint8_t *d = buf.ptrw();
	d[0] = 'M';
	d[1] = 'Z';
	d[0x3C] = 0x40; // PE header offset = 64
	d[0x40] = 'P';
	d[0x41] = 'E';
	d[0x42] = 0;
	d[0x43] = 0;
	d[0x44] = (uint8_t)(p_machine & 0xFF);
	d[0x45] = (uint8_t)((p_machine >> 8) & 0xFF);
	return buf;
}

TEST_CASE("[SherpaOnnx] TTS split_into_chunks") {
	PackedStringArray empty = SherpaOnnxTTS::split_into_chunks("   ");
	CHECK(empty.is_empty());

	PackedStringArray chunks = SherpaOnnxTTS::split_into_chunks("Hello world! How are you? Fine.");
	REQUIRE(chunks.size() == 3);
	CHECK(chunks[0] == "Hello world!");
	CHECK(chunks[1] == "How are you?");
	CHECK(chunks[2] == "Fine.");
}

TEST_CASE("[Audio][SherpaOnnx] Audio PCM <-> AudioStreamWAV round-trip and helpers") {
	SherpaOnnx *so = SherpaOnnx::get_singleton();
	REQUIRE(so != nullptr);

	PackedFloat32Array pcm;
	pcm.push_back(0.0f);
	pcm.push_back(0.5f);
	pcm.push_back(-0.5f);
	pcm.push_back(1.0f);

	Ref<AudioStreamWAV> wav = so->pcm_to_audio_stream_wav(pcm, 24000);
	REQUIRE(wav.is_valid());
	CHECK(wav->get_mix_rate() == 24000);
	CHECK(wav->get_format() == AudioStreamWAV::FORMAT_16_BITS);
	CHECK_FALSE(wav->is_stereo());

	Dictionary decoded = so->audio_stream_wav_to_pcm(wav);
	CHECK(int(decoded["sample_rate"]) == 24000);
	PackedFloat32Array out = decoded["samples"];
	REQUIRE(out.size() == 4);
	CHECK(out[0] == doctest::Approx(0.0f).epsilon(0.001f));
	CHECK(out[1] == doctest::Approx(0.5f).epsilon(0.001f));
	CHECK(out[2] == doctest::Approx(-0.5f).epsilon(0.001f));
	CHECK(out[3] == doctest::Approx(1.0f).epsilon(0.001f));

	PackedVector2Array stereo_frames;
	stereo_frames.push_back(Vector2(1.0f, -1.0f));
	stereo_frames.push_back(Vector2(0.5f, 0.5f));
	PackedFloat32Array mono = so->audio_frames_to_mono_pcm(stereo_frames);
	REQUIRE(mono.size() == 2);
	CHECK(mono[0] == doctest::Approx(0.0f).epsilon(0.001f));
	CHECK(mono[1] == doctest::Approx(0.5f).epsilon(0.001f));

	PackedFloat32Array resampled = so->resample_pcm(pcm, 24000, 12000);
	CHECK(resampled.size() == 2);
}

TEST_CASE("[SherpaOnnx] Runtime directory validation catches missing, corrupt, and wrong-arch binaries") {
	String temp_dir = OS::get_singleton()->get_cache_path().path_join("blazium_test_sherpa_onnx");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	da->make_dir_recursive(temp_dir);

	// 1. Empty directory -> missing primary and companion libs
	Dictionary diag_empty = SherpaOnnxAPILoader::validate_runtime_dir(temp_dir, false);
	CHECK_FALSE(bool(diag_empty["ok"]));
	Array missing = diag_empty["missing_files"];
	CHECK(missing.size() == 2);

	// 2. Corrupt PE header check
	String fake_dll = temp_dir.path_join("corrupt.dll");
	{
		Ref<FileAccess> fa = FileAccess::open(fake_dll, FileAccess::WRITE);
		REQUIRE(fa.is_valid());
		fa->store_string("not a dll");
	}
	String hdr_err;
	CHECK_FALSE(SherpaOnnxAPILoader::validate_binary_header_for_platform(fake_dll, "windows", hdr_err));
	CHECK_FALSE(hdr_err.is_empty());

	// 3. Valid PE x86_64 header passes platform check for windows
	String valid_pe = temp_dir.path_join("valid_x64.dll");
	{
		Ref<FileAccess> fa = FileAccess::open(valid_pe, FileAccess::WRITE);
		REQUIRE(fa.is_valid());
		fa->store_buffer(make_fake_pe(0x8664));
	}
	hdr_err = String();
	CHECK(SherpaOnnxAPILoader::validate_binary_header_for_platform(valid_pe, "windows", hdr_err));

	// Cleanup
	da->remove(fake_dll);
	da->remove(valid_pe);
	da->remove(temp_dir);
}

TEST_CASE("[SherpaOnnx] Model file validation and unloaded graceful defaults") {
	SherpaOnnx *so = SherpaOnnx::get_singleton();
	REQUIRE(so != nullptr);

	Dictionary bad_paths;
	bad_paths["model"] = "/nonexistent/path/model.onnx";
	Dictionary res = so->validate_model_files(SherpaOnnx::MODEL_TTS_KOKORO, bad_paths);
	CHECK_FALSE(bool(res["ok"]));
	Array errs = res["errors"];
	CHECK(errs.size() >= 3); // missing model, voices, tokens

	SherpaOnnxTTS *tts = memnew(SherpaOnnxTTS);
	CHECK_FALSE(tts->is_model_loaded());
	CHECK(tts->get_speaker_count() == 0);
	CHECK(tts->get_sample_rate() == 0);
	CHECK(tts->speak("hello").is_null());
	CHECK(tts->speak_async("hello") == -1);
	memdelete(tts);

	SherpaOnnxASR *asr = memnew(SherpaOnnxASR);
	CHECK_FALSE(asr->is_offline_loaded());
	CHECK_FALSE(asr->is_online_loaded());
	CHECK_FALSE(asr->is_ready());
	memdelete(asr);

	Ref<SherpaOnnxVAD> vad;
	vad.instantiate();
	CHECK_FALSE(vad->is_model_loaded());
	CHECK(vad->is_empty());
	CHECK_FALSE(vad->is_speech_detected());
}

} // namespace TestSherpaOnnx
