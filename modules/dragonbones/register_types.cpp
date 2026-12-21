/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                        https://blazium.app                             */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "register_types.h"

#include "dragonbones_adapter.h"
#include "dragonbones_armature.h"
#include "dragonbones_refs.h"
#include "dragonbones_resource.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

static Ref<ResourceFormatLoaderDragonBones> dragonbones_loader;
static DragonBonesFactory *dragonbones_factory = nullptr;

void initialize_dragonbones_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	dragonBones::BlzFactory::create();

	GDREGISTER_CLASS(DragonBonesResource);
	GDREGISTER_CLASS(DragonBonesArmature);
	GDREGISTER_CLASS(DragonBonesFactory);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesArmatureRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesAnimationRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesAnimationStateRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesSlotRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesBoneRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesTransformRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesEvent);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesSkinRef);
	GDREGISTER_ABSTRACT_CLASS(DragonBonesArmatureDataRef);

	dragonbones_factory = memnew(DragonBonesFactory);
	Engine::get_singleton()->add_singleton(Engine::Singleton("DragonBonesFactory", DragonBonesFactory::get_singleton()));

	// In front of the JSON loader, which would otherwise take *_ske.json.
	dragonbones_loader.instantiate();
	ResourceLoader::add_resource_format_loader(dragonbones_loader, true);
}

void uninitialize_dragonbones_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	ResourceLoader::remove_resource_format_loader(dragonbones_loader);
	dragonbones_loader.unref();
	if (dragonbones_factory) {
		Engine::get_singleton()->remove_singleton("DragonBonesFactory");
		memdelete(dragonbones_factory);
		dragonbones_factory = nullptr;
	}
	dragonBones::BlzFactory::destroy();
}
