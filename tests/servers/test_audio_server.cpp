/**************************************************************************/
/*  test_audio_server.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_server)

#include "core/io/marshalls.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/effects/audio_effect_amplify.h"
#include "servers/audio/effects/audio_effect_capture.h"
#include "servers/audio/effects/audio_effect_delay.h"
#include "servers/audio/effects/audio_effect_filter.h"
#include "servers/audio/effects/audio_effect_hard_limiter.h"
#include "servers/audio/effects/audio_effect_reverb.h"
#include "servers/audio/effects/audio_effect_spectrum_analyzer.h"
#include "servers/movie_writer/movie_writer.h"

namespace TestAudioServer {

class PlaybackMock : public AudioStreamPlayback {
	GDSOFTCLASS(PlaybackMock, AudioStreamPlayback);

public:
	static inline int alive = 0;

	virtual bool is_playing() const override { return true; }
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		for (int i = 0; i < p_frames; i++) {
			p_buffer[i] = AudioFrame(0, 0);
		}
		return p_frames;
	}

	PlaybackMock() { alive++; }
	~PlaybackMock() { alive--; }
};

TEST_CASE("[Audio][AudioServer] Playbacks and effects are gone before the scripts are finished") {
	AudioServer *server = AudioServer::get_singleton();
	Vector<AudioFrame> volumes;
	volumes.resize(AuSC::MAX_CHANNELS_PER_BUS);
	volumes.fill(AudioFrame(0, 0));

	ObjectID effect_id;
	{
		Ref<PlaybackMock> playing = memnew(PlaybackMock);
		Ref<PlaybackMock> fading = memnew(PlaybackMock);
		Ref<PlaybackMock> paused = memnew(PlaybackMock);
		server->start_playback_stream(playing, "Master", volumes);
		server->start_playback_stream(fading, "Master", volumes);
		server->start_playback_stream(paused, "Master", volumes);
		server->stop_playback_stream(fading);
		server->set_playback_paused(paused, true);

		Ref<AudioEffectAmplify> effect;
		effect.instantiate();
		effect_id = effect->get_instance_id();
		server->add_bus_effect(0, effect);
	}
	CHECK_MESSAGE(PlaybackMock::alive == 3, "The server keeps what nobody else holds.");
	CHECK(ObjectDB::get_instance(effect_id) != nullptr);

	server->release_playbacks_and_effects();

	CHECK(PlaybackMock::alive == 0);
	CHECK(ObjectDB::get_instance(effect_id) == nullptr);
	CHECK(server->get_bus_effect_count(0) == 0);
}

// Mixes on demand rather than from a thread, so that results don't depend on timing.
struct ManualMixer {
	AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();

	// Returns the peak amplitude (0 to 1) of the mixed audio.
	float mix(float p_seconds) {
		LocalVector<int32_t> buffer;
		const int frames = p_seconds * driver->get_mix_rate();
		buffer.resize(frames * driver->get_channels());
		driver->mix_audio(frames, buffer.ptr());
		float peak = 0.0f;
		for (int32_t sample : buffer) {
			peak = MAX(peak, Math::abs(sample / 2147483648.0f));
		}
		AudioServer::get_singleton()->update();
		return peak;
	}

	ManualMixer() {
		driver->finish();
		driver->set_use_threads(false);
		driver->init();
		driver->start();
	}

	~ManualMixer() {
		driver->set_use_threads(true);
	}
};

static Ref<AudioStreamWAV> create_stream(float p_seconds, float p_amplitude = 0.5f) {
	const int mix_rate = AudioServer::get_singleton()->get_mix_rate();
	Vector<uint8_t> data;
	data.resize(int(p_seconds * mix_rate) * 2);
	for (int i = 0; i < data.size() / 2; i++) {
		// Square wave.
		encode_uint16(int16_t(((i / 50) % 2 ? 1 : -1) * p_amplitude * 32767), &data.write[i * 2]);
	}
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_mix_rate(mix_rate);
	stream->set_data(data);
	return stream;
}

static Ref<AudioStreamPlayback> play(const Ref<AudioStream> &p_stream) {
	Ref<AudioStreamPlayback> playback = p_stream->instantiate_playback();
	Vector<AudioFrame> volumes;
	volumes.resize_initialized(AuSC::MAX_CHANNELS_PER_BUS);
	volumes.fill(AudioFrame(1, 1));
	AudioServer::get_singleton()->start_playback_stream(playback, SNAME("Master"), volumes);
	return playback;
}

TEST_SUITE("[Audio][AudioServer]") {
	TEST_CASE("[Audio][AudioServer] Echoes are output even if they are due after the bus would go inactive") {
		ManualMixer mixer;
		Ref<AudioEffectDelay> delay;
		delay.instantiate();
		delay->set_tap1_active(true);
		delay->set_tap1_level_db(0);
		delay->set_tap1_pan(0);
		delay->set_tap2_active(false);

		SUBCASE("Tap") {
			delay->set_tap1_delay_ms(2900);
		}
		SUBCASE("Feedback") {
			delay->set_tap1_active(false);
			delay->set_feedback_active(true);
			delay->set_feedback_delay_ms(2900);
			delay->set_feedback_level_db(-6);
			delay->set_feedback_lowpass(16000);
		}
		AudioServer::get_singleton()->add_bus_effect(0, delay);

		play(create_stream(0.05f));
		CHECK(mixer.mix(0.2f) > 0.1f);
		CHECK(mixer.mix(2.5f) < 0.01f);
		CHECK_MESSAGE(mixer.mix(0.5f) > 0.1f, "The echo should be output on time.");

		// Nothing must be left over for the next sound.
		delay->set_feedback_active(false);
		mixer.mix(7.0f);
		CHECK_FALSE(AudioServer::get_singleton()->is_bus_channel_active(0, 0));
		play(create_stream(0.05f, 0.0f));
		CHECK_MESSAGE(mixer.mix(2.0f) < 0.01f, "Old echoes should not be output along with later sounds.");
	}

	TEST_CASE("[Audio][AudioServer] Reverb tails keep decaying while the bus is muted") {
		ManualMixer mixer;
		Ref<AudioEffectReverb> reverb;
		reverb.instantiate();
		reverb->set_room_size(1.0f);
		reverb->set_damping(0.0f);
		AudioServer::get_singleton()->add_bus_effect(0, reverb);

		play(create_stream(0.05f));
		CHECK(mixer.mix(0.2f) > 0.1f);
		AudioServer::get_singleton()->set_bus_mute(0, true);
		mixer.mix(3.0f);
		AudioServer::get_singleton()->set_bus_mute(0, false);
		mixer.mix(20.0f);
		play(create_stream(0.05f, 0.0f));
		CHECK(mixer.mix(1.0f) < 0.01f);
	}

	TEST_CASE("[Audio][AudioServer] Inaudible filter residue doesn't keep channels active") {
		ManualMixer mixer;
		Ref<AudioEffectLowPassFilter> filter;
		filter.instantiate();
		AudioServer::get_singleton()->add_bus_effect(0, filter);
		Ref<AudioEffectSpectrumAnalyzer> analyzer;
		analyzer.instantiate();
		AudioServer::get_singleton()->add_bus_effect(0, analyzer);

		play(create_stream(0.5f));
		CHECK(mixer.mix(0.2f) > 0.1f);
		mixer.mix(5.0f);
		CHECK_FALSE(AudioServer::get_singleton()->is_bus_channel_active(0, 0));
	}

	TEST_CASE("[Audio][AudioServer] Effect tails aren't cut while they are audible because of the bus volume") {
		ManualMixer mixer;
		Ref<AudioEffectReverb> reverb;
		reverb.instantiate();
		reverb->set_room_size(1.0f);
		reverb->set_damping(0.0f);
		AudioServer::get_singleton()->add_bus_effect(0, reverb);
		AudioServer::get_singleton()->set_bus_volume_db(0, 24.0f);

		play(create_stream(0.5f));
		mixer.mix(11.5f);
		CHECK(mixer.mix(0.5f) > 0.001f);
		AudioServer::get_singleton()->set_bus_volume_db(0, 0.0f);
	}

	TEST_CASE("[Audio][AudioServer] Limiters release their gain reduction after the sound has ended") {
		ManualMixer mixer;
		Ref<AudioEffectHardLimiter> limiter;
		limiter.instantiate();
		limiter->set_pre_gain_db(24.0f);
		limiter->set_ceiling_db(-24.0f);
		limiter->set_release(3.0f);
		AudioServer::get_singleton()->add_bus_effect(0, limiter);

		play(create_stream(0.5f));
		mixer.mix(12.0f);
		CHECK_FALSE(AudioServer::get_singleton()->is_bus_channel_active(0, 0));
		// Amplified to about 0.032, which is below the ceiling.
		play(create_stream(0.05f, 0.002f));
		CHECK(mixer.mix(0.05f) > 0.03f);
	}

	TEST_CASE("[Audio][AudioServer] Effects processing silence don't get stale audio") {
		ManualMixer mixer;
		// Leaves some audio in the bus that is too quiet to keep it active.
		Ref<AudioEffectDelay> delay;
		delay.instantiate();
		delay->set_tap1_active(false);
		delay->set_tap2_active(false);
		delay->set_feedback_active(true);
		delay->set_feedback_delay_ms(100);
		delay->set_feedback_level_db(-1);
		delay->set_feedback_lowpass(16000);
		AudioServer::get_singleton()->add_bus_effect(0, delay);

		Ref<AudioEffectCapture> capture;
		capture.instantiate();
		capture->set_buffer_length(10.0f);
		AudioServer::get_singleton()->add_bus_effect(0, capture);

		play(create_stream(0.05f));
		mixer.mix(15.0f);
		CHECK_FALSE(AudioServer::get_singleton()->is_bus_channel_active(0, 0));
		capture->clear_buffer();
		mixer.mix(0.5f);
		CHECK(capture->get_frames_available() > 0);
		float peak = 0.0f;
		for (const Vector2 &frame : capture->get_buffer(capture->get_frames_available())) {
			peak = MAX(peak, frame.abs().x);
		}
		CHECK(peak == 0.0f);
	}
}

TEST_SUITE("[MovieWriter]") {
	TEST_CASE("[MovieWriter] Audio blocks add up to the duration of the video") {
		for (uint64_t mix_rate : { 44100, 48000 }) {
			for (uint64_t fps : { 1, 24, 30, 59, 60, 144, 239, 300 }) {
				uint64_t total = 0;
				for (uint64_t frame = 0; frame < fps * 10; frame++) {
					const uint32_t block = MovieWriter::calculate_audio_block_frames(mix_rate, fps, frame);
					CHECK_UNARY(block == mix_rate / fps || block == mix_rate / fps + 1);
					total += block;
				}
				CHECK(total == mix_rate * 10);
			}
		}
	}
}

} // namespace TestAudioServer
