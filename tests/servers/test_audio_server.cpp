/**************************************************************************/
/*  test_audio_server.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_server)

#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/effects/audio_effect_amplify.h"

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

} // namespace TestAudioServer
