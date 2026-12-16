/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COASEASONALBGRULES_H
#define _PLAYERBOT_COASEASONALBGRULES_H

// The rules of the seasonal battlegrounds without the core, for tests/coa_seasonal_bg_rules.cpp.
namespace CoaSeasonalBgRules
{
// The type whose tactics a battleground follows: a random one is known by the map drawn, and a seasonal version of a
// battleground (Winter Veil's Warsong Gulch and Arathi Basin) by the battleground it stands for.
template <class Type, class BaseOf>
Type PlayedType(Type queued, Type drawn, Type random, BaseOf const& baseOf)
{
    return baseOf(queued == random ? drawn : queued);
}

// The ground at a waypoint recorded on the original map. The snow of the winter Arathi Basin lies up to 7 yards above
// those points (19 at one), and a height looked up from under the ground finds nothing: it is looked for higher and
// higher. valid(height) tells a ground found; with none, the recorded height is kept.
template <class HeightAt, class Valid>
float LiftToGround(float z, HeightAt const& heightAt, Valid const& valid)
{
    for (float lift = 0.0f; lift <= 24.0f; lift += 4.0f)
    {
        float const ground = heightAt(z + lift);
        if (valid(ground))
            return ground;
    }
    return z;
}
}  // namespace CoaSeasonalBgRules

#endif
