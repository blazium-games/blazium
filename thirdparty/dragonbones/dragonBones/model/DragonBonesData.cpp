#include "DragonBonesData.h"
#include <algorithm>
#include <iterator>
#include "UserData.h"
#include "ArmatureData.h"


DRAGONBONES_NAMESPACE_BEGIN

void DragonBonesData::_onClear()
{
    for (const auto& pair : armatures)
    {
        pair.second->returnToPool();
    }

    if (binary != nullptr)
    {
        delete[] binary; // Blazium: allocated with new[].
    }

    if (userData != nullptr)
    {
        userData->returnToPool();
    }

    autoSearch = false;
    frameRate = 0;
    version = "";
    name = "";
    frameIndices.clear();
    cachedFrames.clear();
    armatureNames.clear();
    armatures.clear();
    binary = nullptr;
    intArray = nullptr;
    floatArray = nullptr;
    frameIntArray = nullptr;
    frameFloatArray = nullptr;
    frameArray = nullptr;
    timelineArray = nullptr;
    std::fill(std::begin(arraySizes), std::end(arraySizes), 0);
    userData = nullptr;
}

void DragonBonesData::addArmature(ArmatureData* value)
{
    if (armatures.find(value->name) != armatures.end()) 
    {
        DRAGONBONES_ASSERT(false, "Same armature: " + value->name);
        value->returnToPool(); // Blazium.
        return;
    }

    value->parent = this;
    armatures[value->name] = value;
    armatureNames.push_back(value->name);
}

DRAGONBONES_NAMESPACE_END
