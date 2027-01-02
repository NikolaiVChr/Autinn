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

// Clash: a crash-cymbal. The module is MetalDrum (Autinn-metaldrum.hpp), the sound Autinn-metal.hpp.
// Accent as on Stomp and Punch: harder into the drive (chosen by ear).
struct ClashTraits {
	using Voice = metal::ClashVoice;
	static constexpr bool HAS_CHOKE = true;
	static constexpr float DRIVE_DEFAULT = 0.5f;   // by ear: 1 squeezes the attack flat
	static constexpr bool ACCENT_AS_VELOCITY = false;
	static constexpr bool ACCENT_AS_DRIVE = true;
	static float plainVelocity() { return 1.0f; }
	static const char* characterName() { return "Bloom"; }
	static const char* washName() { return "Wash"; }
	static constexpr bool CHARACTER_IN_DB = true;
	static constexpr bool WASH_IN_DB = true;
	static const char* panel() { return "res/CrashModule.svg"; }
	static void init(Voice& v, float rate, uint32_t seedA, uint32_t seedB) { metal::initClash(v, rate, seedA, seedB); }
	// bloom, wash, ping
	static void setAmounts(Voice& v, float character, float wash) { v.setAmounts(character, wash, 1.0f); }
};

Model *modelCrash = createModel<MetalDrum<ClashTraits>, MetalDrumWidget<ClashTraits>>("Crash");