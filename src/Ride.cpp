#include "Autinn.hpp"
#include "Autinn-metaldrum.hpp"

/*

	Autinn VCV Rack Plugin
	Copyright (C) 2026  Nikolai V. Chr.

	This program is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program.  If not, see <https://www.gnu.org/licenses/>.

**/

// Cruise: a ride-cymbal. The module is MetalDrum (Autinn-metaldrum.hpp), the sound Autinn-metal.hpp.
// Accent as velocity (chosen by ear): a plain hit darker, an accented one brighter and louder. See
// metal::RIDE_PLAIN_VELOCITY.
struct CruiseTraits {
	using Voice = metal::CymbalVoice;
	static constexpr bool HAS_CHOKE = true;
	static constexpr float DRIVE_DEFAULT = 0.0f;
	static constexpr bool ACCENT_AS_VELOCITY = true;
	static constexpr bool ACCENT_AS_DRIVE = false;
	static float plainVelocity() { return metal::RIDE_PLAIN_VELOCITY; }
	static const char* characterName() { return "Ping"; }
	static const char* washName() { return "Wash"; }
	static constexpr bool CHARACTER_IN_DB = true;
	static constexpr bool WASH_IN_DB = true;
	static const char* panel() { return "res/RideModule.svg"; }
	static void init(Voice& v, float rate, uint32_t seedA, uint32_t seedB) { metal::initCruise(v, rate, seedA, seedB); }
	// bloom, wash, ping
	static void setAmounts(Voice& v, float character, float wash) { v.setAmounts(1.0f, wash, character); }
};

Model *modelRide = createModel<MetalDrum<CruiseTraits>, MetalDrumWidget<CruiseTraits>>("Ride");