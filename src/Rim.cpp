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

// Edgy: a rim-shot. The module is MetalDrum (Autinn-metaldrum.hpp), the sound Autinn-metal.hpp.
// Accent as on Stomp and Punch: harder into the drive (chosen by ear: as velocity it was hardly heard, as the
// modal rim drives its own saturation hard). No choke: a rim shot is over in a moment.
struct EdgyTraits {
	using Voice = metal::RimVoice;
	static constexpr bool HAS_CHOKE = false;
	static constexpr float DRIVE_DEFAULT = 1.0f;
	static constexpr bool ACCENT_AS_VELOCITY = false;
	static constexpr bool ACCENT_AS_DRIVE = true;
	static float plainVelocity() { return 1.0f; }
	static const char* characterName() { return "Wires"; }
	static const char* washName() { return "Body"; }
	static constexpr bool CHARACTER_IN_DB = true;
	static constexpr bool WASH_IN_DB = true;
	static const char* panel() { return "res/RimModule.svg"; }
	static void init(Voice& v, float rate, uint32_t seedA, uint32_t seedB) { metal::initEdgy(v, rate, seedA, seedB); }
	// WIRES is the noise layer (wash), BODY the head (ping)
	static void setAmounts(Voice& v, float character, float wash) { v.setAmounts(1.0f, character, wash); }
};

Model *modelRim = createModel<MetalDrum<EdgyTraits>, MetalDrumWidget<EdgyTraits>>("Rim");