/**************************************************************************/
/*  ai_controller_randy_backend.h                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_controller_backend.h"

#include "core/math/random_number_generator.h"

// Deterministic/seeded random ("Randy"-style) testing backend.
// Picks a valid action and synthesizes JSON-Schema-compliant arguments for automated fuzzing.
class AIControllerRandyBackend : public AIControllerBackend {
	GDCLASS(AIControllerRandyBackend, AIControllerBackend);

	Ref<RandomNumberGenerator> rng;
	int64_t seed_value = 0;

	Variant _synthesize_value(const Dictionary &p_schema, int p_depth = 0);

protected:
	static void _bind_methods();

public:
	void set_seed(int64_t p_seed);
	int64_t get_seed() const { return seed_value; }

	Variant generate_sample_for_schema(const Dictionary &p_schema);

	virtual Dictionary decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info) override;

	AIControllerRandyBackend();
	~AIControllerRandyBackend() = default;
};
