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

// Shut: a closed hi-hat. The module is MetalDrum (Autinn-metaldrum.hpp), the sound Autinn-metal.hpp.
// Accent as velocity and drive: velocity alone was hardly heard. No choke: it is over in a moment.
struct ShutTraits {
	using Voice = metal::CymbalVoice;
	static constexpr bool HAS_CHOKE = false;
	static constexpr float DRIVE_DEFAULT = 0.5f;
	static constexpr bool ACCENT_AS_VELOCITY = true;
	static constexpr bool ACCENT_AS_DRIVE = true;
	static float plainVelocity() { return metal::SHUT_PLAIN_VELOCITY; }
	static const char* characterName() { return "Attack"; }
	static const char* washName() { return "Loose"; }
	static constexpr bool CHARACTER_IN_DB = false;
	static constexpr bool WASH_IN_DB = false;
	static const char* panel() { return "res/ClosedHatModule.svg"; }
	static void init(Voice& v, float rate, uint32_t seedA, uint32_t seedB) { metal::initShut(v, rate, seedA, seedB); }
	// bloom, wash, ping
	static void setAmounts(Voice& v, float character, float wash) { v.setAmounts(1.0f, wash, character); }
};

Model *modelClosedHat = createModel<MetalDrum<ShutTraits>, MetalDrumWidget<ShutTraits>>("ClosedHat");