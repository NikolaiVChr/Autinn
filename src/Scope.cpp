#include <array>

#include "Autinn.hpp"
#include "Autinn-dsp.hpp"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>
#ifndef METAMODULE
#include <tag.hpp>// module tags, for outputSignalKind(). rack.hpp doesn't include it.
#endif

#ifdef METAMODULE
// MetaModule has about 290MB for all modules and plugins together, so we use 1MB per poly channel instead of 4MB.
// 2^18 (5.5 seconds at 48khz, slowest 0.27 s/div on the 8 x 20 grid). Scope::maxTimeDiv() caps time/div to fit.
static constexpr int BUFFER_SIZE = 1 << 18;
#else
static constexpr int BUFFER_SIZE = 1 << 20;// 2^20 (5.4 seconds at 192khz) - 2^22 (22 seconds at 192khz)
#endif
static constexpr int BUFFER_MASK = BUFFER_SIZE - 1;// BUFFER_SIZE must be a power of 2
// The display treats a sample as overwritten once it is older than BUFFER_SIZE - BUFFER_GUARD samples,
// even though it is only really overwritten at BUFFER_SIZE.
// Why: the UI thread draws while the audio thread keeps writing. During one frame the audio thread
// overwrites the oldest samples, so a frame must stay a bit away from them, or it could show new samples
// where old ones were expected. 4096 samples (85 ms at 48khz) with 2^20, 1024 (21 ms) with 2^18.
// Scope::maxTimeDiv() also leaves this out, so one screen always fits in what the display may use.
static constexpr int BUFFER_GUARD = BUFFER_SIZE / 256;
// Grid layouts. Both keep the cells close to square on the 193 x 80 mm display (approx effective 1:1), so X-Y plots stay round.
//  8 x 20: audio scope std. The default, and what patches without a "grid" key load as.
// 12 x 30: 1 V/div shows +-6 V and 2 V/div shows +-12 V, so +-5 V and +-10 V signals nearly fill the height.
constexpr int GRID_8X20 = 0;
constexpr int GRID_12X30 = 1;
constexpr int NUM_GRIDS = 2;
// On both, time/div is capped so one screen fits in BUFFER_SIZE (see Scope::maxTimeDiv()).
struct GridLayout {
	float divsVert;  // total vert divs
	float divsHoriz; // total horiz divs
};
static const GridLayout gridLayouts[NUM_GRIDS] = {
	{ 8.0f, 20.0f},
	{12.0f, 30.0f},
};
static constexpr float POS_KNOB_DIVS = 5.0f;// pos knob range in divs, each way. Same for all grids, so saved positions keep their meaning.
static constexpr float TRIG_AUTO_MIN_TIMEOUT = 0.04f;    // seconds
static constexpr float TRIG_AUTO_MAX_TIMEOUT = 20.5f;    // seconds (was 0.2 before poly)
static constexpr double AUTO_TIME_PERIOD_MAX = 10.0; // seconds
static constexpr double AUTO_TIME_PERIOD_MIN = 0.000025; // seconds, 40kHz
constexpr int TRIG_SOURCE_EXT = 4;
static constexpr float TRIG_HYSTERESIS = 0.1f; // will be multiplied by V/Div except for ext. trigger
static constexpr float AUTO_TIME_KNOB_OFF = 50.0f;
static constexpr float BLINK_HZ = 2.0f;
// After a cable is plugged into a channel input and CV or audio was to be picked from its source (see
// Scope::cvModeAuto), the CV light blinks fast this long: green when it was picked, red when the source
// didn't tell and the channel kept what it had. Then it shows the channel's choice again (white = CV).
static constexpr float CV_AUTO_BLINK_S = 1.5f;
static constexpr float CV_AUTO_BLINK_HZ = 5.0f;// on/off cycles per second
constexpr int CV_AUTO_NONE = 0;// no blinking asked for
constexpr int CV_AUTO_PICKED = 1;// picked: blink green
constexpr int CV_AUTO_UNKNOWN = 2;// could not tell: blink red
constexpr int TRIG_MODE_AUTO = 0; // wait TRIG_AUTO_MIN_TIMEOUT then trigger even if no trigger found
constexpr int TRIG_MODE_NORM = 1; // wait forever for trigger to be found
constexpr int TRIG_MODE_SOLO = 2; // freeze when finding trigger
constexpr int TRIG_MODE_XY   = 3; // Lissajous
constexpr bool TRIG_EDGE_RISE = true;
constexpr bool TRIG_EDGE_FALL = false;
// Where on the screen the trigger is: how much of the screen shows what came before it (pre-trigger).
// Not in X-Y, which has no time axis. Saved as these numbers, so never renumber them.
constexpr int TRIG_POS_LEFT = 0;   // at the left edge: nothing before the trigger (as before this setting existed)
constexpr int TRIG_POS_2DIV = 1;   // 2 divisions in
constexpr int TRIG_POS_HALF = 2;   // in the middle
constexpr int NUM_TRIG_POS = 3;
// What the trigger is doing. The trigger source light shows it (see Scope::updateLights()) and its tooltip
// says it (see TriggerStatusLightInfo).
constexpr int TRIG_STATUS_SCANNING  = 0;// looking for a trigger (light blinks)
constexpr int TRIG_STATUS_ROLLING   = 1;// the same, while Auto or X-Y shows the signal as it comes, as no trigger came in time (blinks)
constexpr int TRIG_STATUS_PRE_FILL  = 2;// waiting for the part of the screen before the trigger to fill (blinks)
constexpr int TRIG_STATUS_HOLDOFF   = 3;// holdoff after a sweep (pulses)
constexpr int TRIG_STATUS_NO_CABLE  = 4;// the trigger source has no cable (dim)
constexpr int TRIG_STATUS_CAPTURING = 5;// a sweep is being recorded (on)
constexpr int TRIG_STATUS_FROZEN    = 6;// (on)
constexpr int STATS_OFF = 0;
constexpr int STATS_ONE = 1;
constexpr int STATS_ALL = 2;
static constexpr float SCALE_DEFAULT = 2.0f;
constexpr int SCALE_DEFAULT_KNOB = 3;
static constexpr float SCALE_KNOB_MIN = -1.0f; // OFF
static constexpr float SCALE_KNOB_MAX = 11.0f; // 5 mV/Div
static constexpr float TIME_KNOB_MIN = -5.0f; //   from  10µs
static constexpr float TIME_KNOB_MAX = 0.0f; //      to   1s
static constexpr float HOLDOFF_KNOB_MIN = -4.0f;// from 100µs
static constexpr float HOLDOFF_KNOB_MAX = 1.0f; //   to  10s
// Holdoff at or below this many seconds is no holdoff: the lowest knob setting (100 µs) and the bit just above it.
static constexpr float HOLDOFF_ZERO_S = 0.00011f;
static constexpr float TRIG_FOUND_TIMER = 0.1f;

// display
static constexpr float WAVE_PX_OFFSET = 0.5f;
static constexpr float WAVE_START_PX = -1.0;
static constexpr int XY_SAMPLE_DECIMATION = 6000;// 6000 points is enough to look like a smooth curve on a 1080p screen.
static constexpr int STATS_DECIMATION_THRESHOLD = 24000;//   scanning up to 16,000 before we bother optimizing.
static constexpr float STROKE_WAVE = 0.8f;
static constexpr float STROKE_WAVE_POLY = 0.7f;
static constexpr float PX_WAVE = 0.5f;
static constexpr float PX_WAVE_POLY = 1.0f;
static constexpr float STROKE_SCANLINE = 0.8f;
static constexpr float STROKE_XY = 1.0f;
static constexpr float STROKE_TRIGGER = 0.8f;
static constexpr float STROKE_TRIGGER_ALPHA = 0.75f;
static constexpr float FONTSIZE_STATS = 12.0f;
static constexpr float STATS_BOX_HEIGHT = 16.0f;// height of one line of stats
static constexpr float FONTSIZE_TRIGGER = 12.0f;
static constexpr NVGlineCap LINEJOIN_WAVE_ZOOM_OUT = NVG_BEVEL;// NVG_ROUND, NVG_BEVEL, NVG_MITER
static constexpr NVGlineCap LINECAP_WAVE_ZOOM_OUT = NVG_BUTT;// NVG_BUTT, NVG_SQUARE, NVG_ROUND
static constexpr NVGlineCap LINEJOIN_WAVE_ZOOM_IN = NVG_BEVEL;// NVG_ROUND, NVG_BEVEL, NVG_MITER
static constexpr NVGlineCap LINECAP_WAVE_ZOOM_IN = NVG_BUTT;// NVG_BUTT, NVG_SQUARE, NVG_ROUND
static constexpr NVGlineCap LINEJOIN_XY = NVG_ROUND;// NVG_ROUND, NVG_BEVEL, NVG_MITER
static constexpr NVGlineCap LINECAP_XY = NVG_ROUND;// NVG_BUTT, NVG_SQUARE, NVG_ROUND
static constexpr int ALPHA_WAVE = 255;
static constexpr int ALPHA_XY = 200;
static const NVGcolor colorLabels = nvgRGBA(0, 0, 0, 160);  // black, transparent
static const NVGcolor color0 = nvgRGBA(255, 230, 50, ALPHA_WAVE);  // Yellow
static const NVGcolor color1 = nvgRGBA(255, 55, 55, ALPHA_WAVE);   // Red
static const NVGcolor color2 = nvgRGBA(50, 255, 50, ALPHA_WAVE);    // Green
static const NVGcolor color3 = nvgRGBA(50, 150, 255, ALPHA_WAVE);  // Blue
static const NVGcolor colorExt = nvgRGBA(255, 255, 255, 255);// white
static const NVGcolor colorScanLine = nvgRGBA(255, 255, 255, 60);// faint white
static const NVGcolor colorXY1 = nvgRGBA(100, 255, 200, ALPHA_XY);//cyan
static const NVGcolor colorXY2 = nvgRGBA(255, 100, 255, ALPHA_XY);//magenta
static const NVGcolor colorBaseline = nvgRGBA(255, 255, 255, 100);// faint white
static const NVGcolor colorCenterline = nvgRGBA(200, 200, 200, 100);//light gray
static const NVGcolor colorMenuUnpatched = nvgRGBA(85, 85, 85, 30);
static const NVGcolor colorMenuUnpatchedText = nvgRGB(51, 51, 51);
static const NVGcolor colorMenuPatchedText = nvgRGB(170, 170, 170);
static const NVGcolor colorMenuActiveText = nvgRGB(255, 255, 255);
static const NVGcolor colorMenuInactiveText = nvgRGB(20, 20, 20);
static const NVGcolor colorMenuActiveHiddenText = nvgRGB(136, 136, 136);
static const NVGcolor colorMenuGrayLight = nvgRGBA(170, 170, 170, 100);
static const NVGcolor colorMenuGrayDark = nvgRGBA(51, 51, 51, 100);
static const NVGcolor colorMenuGridStroke = nvgRGBA(68, 68, 68, 255);
static const NVGcolor colorMenuSeparators = nvgRGBA(68, 68, 68, 255);
static const NVGcolor colorMenuBackground = nvgRGBA(20, 20, 20, 255);
static constexpr float colorMenuUnpatchedThemeAlpha = 0.3f;

static std::vector<std::string> scales = {
	"OFF","20 V/Div","10 V/Div","5 V/Div","2 V/Div", "1 V/Div","0.5 V/Div",
	"0.2 V/Div","0.1 V/Div","50 mV/Div","20 mV/Div","10 mV/Div", "5 mV/Div"
};
static float getScale(int knob) {
	switch (knob) {
	case -1: return -1.0f;
	case 0: return 20.0f;
	case 1: return 10.0f;
	case 2: return  5.0f;
	case 3: return  2.0f;
	case 4: return  1.0f;
	case 5: return  0.5f;
	case 6: return  0.2f;
	case 7: return  0.1f;
	case 8: return  0.05f;
	case 9: return  0.02f;
	case 10: return  0.01f;
	case 11: return 0.005f;
	default: return SCALE_DEFAULT;
	}
}

// Time/div knob. Shows the time/div actually used, which Scope::maxTimeDiv() caps.
// Defined after Scope.
struct TimeDivQuantity : ParamQuantity {
	float getDisplayValue() override;
	std::string getDescription() override;
};

// Holdoff knob. At its lowest setting there is no holdoff at all (see HOLDOFF_ZERO_S),
// so the tooltip shows Off there instead of 0.0001 s.
// Samples per block in a ScopeBuffer's summaries. Blocks are aligned to the sample counts (and so to the
// buffer indices): block n holds the samples counted 16n to 16n + 15, wherever the screen or a trigger is.
// Big blocks are the same with 256 samples (16 blocks), so a pixel covering many samples needs few reads.
static constexpr int BLOCK_SHIFT = 4;
static constexpr int BLOCK_SIZE = 1 << BLOCK_SHIFT;// 16
static constexpr int BLOCK_MASK = BLOCK_SIZE - 1;
static constexpr int BIG_BLOCK_SHIFT = 8;
static constexpr int BIG_BLOCK_SIZE = 1 << BIG_BLOCK_SHIFT;// 256
static constexpr int BIG_BLOCK_MASK = BIG_BLOCK_SIZE - 1;
// A (big) block the write head is in is never wholly in the buffer, as its samples past the head are a
// lap old and so within BUFFER_GUARD of being overwritten (see Scope::sampleInBuffer()). So a summary is
// only ever worked out from a complete block, never one that mixes this lap with the last.
static_assert(BUFFER_GUARD >= BIG_BLOCK_SIZE, "a block summary must never be worked out while its block is being written");

// The lowest and highest sample of one block, and where in the block each first is (0 to its size - 1).
struct BlockSummary {
	float minV = 0.0f;
	float maxV = 0.0f;
	uint8_t minPos = 0;
	uint8_t maxPos = 0;
	// Which samples this summary is of: the count of the block's first sample, with bit 0 set (block starts
	// are multiples of 16, so that bit is free). 0, as when allocated, is then never a match.
	uint32_t stamp = 0;

	/// Add the block's next sample, at pos. < and >, not <= and >=: keep where each is the first time.
	void add(const float v, const uint8_t pos) {
		if (v < minV) {
			minV = v;
			minPos = pos;
		}
		if (v > maxV) {
			maxV = v;
			maxPos = pos;
		}
	}
};

// The recorded samples of one input's poly channel, plus a summary of each block of them.
// When a pixel covers many samples, the display reads the summaries of the blocks that lie wholly inside the
// pixel, and only the single samples at its two ends, so it finds the true lowest and highest sample without
// reading them all (see Scope::scanMinMax()). Reading every n-th sample instead could miss short pulses.
// The audio thread only writes the samples. The summaries are the UI thread's: it works one out from the
// samples the first time it needs it, and keeps it (see block()). The audio thread so pays nothing for them,
// and the UI thread only for the blocks written since the last frame, plus once for a whole screen when it
// is first drawn (when time/div changes, the blocks stay the same: they are aligned to the counts).
struct ScopeBuffer {
	float samples[BUFFER_SIZE] = {};
	mutable BlockSummary blocks[BUFFER_SIZE / BLOCK_SIZE] = {};// UI thread only
	mutable BlockSummary bigBlocks[BUFFER_SIZE / BIG_BLOCK_SIZE] = {};// UI thread only

	/// UI thread: the summary of the block whose first sample has this count. The whole block must be in the
	/// buffer (see Scope::sampleInBuffer()): then its samples are all written and none is being overwritten,
	/// so the summary is right, and stays right for as long as the block is in the buffer. When the ring has
	/// come round and the block holds newer samples, their count differs from the stamp, so it is worked out again.
	const BlockSummary& block(const uint32_t count) const {
		const int index = int(count & BUFFER_MASK);
		BlockSummary& s = blocks[index >> BLOCK_SHIFT];
		const uint32_t stamp = count | 1u;
		if (s.stamp != stamp) {
			s.minV = s.maxV = samples[index];
			s.minPos = s.maxPos = 0;
			for (int pos = 1; pos < BLOCK_SIZE; pos++) {
				s.add(samples[index + pos], uint8_t(pos));// a block never crosses the buffer's end
			}
			s.stamp = stamp;
		}
		return s;
	}

	/// UI thread: the same for a big block, worked out from its blocks.
	const BlockSummary& bigBlock(const uint32_t count) const {
		BlockSummary& s = bigBlocks[(count & BUFFER_MASK) >> BIG_BLOCK_SHIFT];
		const uint32_t stamp = count | 1u;
		if (s.stamp != stamp) {
			const BlockSummary& first = block(count);
			s.minV = first.minV;
			s.maxV = first.maxV;
			s.minPos = first.minPos;
			s.maxPos = first.maxPos;
			for (int i = 1; i < BIG_BLOCK_SIZE / BLOCK_SIZE; i++) {
				// a later block only wins when it is lower or higher, so the first time is kept
				const BlockSummary& b = block(count + uint32_t(i * BLOCK_SIZE));
				if (b.minV < s.minV) {
					s.minV = b.minV;
					s.minPos = uint8_t(i * BLOCK_SIZE + b.minPos);
				}
				if (b.maxV > s.maxV) {
					s.maxV = b.maxV;
					s.maxPos = uint8_t(i * BLOCK_SIZE + b.maxPos);
				}
			}
			s.stamp = stamp;
		}
		return s;
	}
};

// Lowest and highest of a set of samples, and where (an offset) each first is. See Scope::scanMinMax().
struct MinMax {
	float minV = 100.0f;
	float maxV = -100.0f;
	int minOffset = 0;
	int maxOffset = 0;
	bool found = false;

	/// Add samples in the order they came.
	void add(const float v, const int sampleOffset) {
		if (v < minV) {
			minV = v;
			minOffset = sampleOffset;
		}
		if (v > maxV) {
			maxV = v;
			maxOffset = sampleOffset;
		}
		found = true;
	}
};

// Tooltip of the trigger source light: says what the trigger is doing (see TRIG_STATUS_SCANNING).
struct TriggerStatusLightInfo : LightInfo {
	std::string getDescription() override;
};

struct HoldoffQuantity : ParamQuantity {
	bool isOff() {
		return getDisplayValue() <= HOLDOFF_ZERO_S;
	}
	std::string getDisplayValueString() override {
		if (isOff()) return "Off";
		return ParamQuantity::getDisplayValueString();
	}
	// Rack puts the unit after the value (Quantity::getString()), so without this it read "Off s".
	std::string getUnit() override {
		if (isOff()) return "";
		return ParamQuantity::getUnit();
	}
};

struct Scope : Module {

	enum ParamIds {
		POS_A_PARAM,
		POS_B_PARAM,
		POS_C_PARAM,
		POS_D_PARAM,
		TIME_PARAM,
		HOLDOFF_PARAM,
		TRIG_LEVEL_PARAM,
		TRIG_SOURCE_PARAM,
		TRIG_MODE_PARAM,
		TRIG_EDGE_PARAM,
		FREEZE_PARAM,
		AUTO_TIME_PARAM,
		STATS_PARAM,
		SCALE_A_PARAM,
		SCALE_B_PARAM,
		SCALE_C_PARAM,
		SCALE_D_PARAM,
		ENUMS(CV_OR_AUDIO_PARAM, 4),
		DEBUG_1,
		DEBUG_2,
		NUM_PARAMS
	};
	enum InputIds {
		A_INPUT,
		B_INPUT,
		C_INPUT,
		D_INPUT,
		CV_TRIG_EXT_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		CV_TRIG_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		ENUMS(TRIG_SOURCE_LIGHT_RGB, 3),
		TRIG_MODE_AUTO_LIGHT,
		TRIG_MODE_NORM_LIGHT,
		TRIG_MODE_SOLO_LIGHT,
		TRIG_MODE_XY_LIGHT,
		TRIG_EDGE_FALL_LIGHT,
		TRIG_EDGE_RISE_LIGHT,
		ENUMS(FREEZE_LIGHT_RGB, 3),
		AUTO_TIME_LIGHT,
		TRIG_FOUND_LIGHT,
		ENUMS(CV_OR_AUDIO_LIGHT_RGB, 4 * 3),// per channel red, green, blue (all three: white)
		NUM_LIGHTS
	};

	dsp::SchmittTrigger trigSchmitt;
	dsp::BooleanTrigger trigPulse;
	dsp::BooleanTrigger freezeBtnTrig;
	dsp::BooleanTrigger autoTimeBtnTrig;
	dsp::BooleanTrigger statsBtnTrig;
	dsp::BooleanTrigger cvModeTrig[4];
	dsp::PulseGenerator trigOutPulse;

	// transient
	// The sample buffers, one per input and poly channel: [input][poly channel].
	// Who owns what (see manageBuffers() and readPolyphony()):
	// - Only the UI thread allocates and frees them, never the audio thread. Allocating and zeroing
	//   4 MB per poly channel inside process() made the audio drop out when a poly cable was plugged in.
	// - buffer[][] holds what the UI thread has published. The display reads it (it runs on the UI thread too).
	// - bufferAudio[][] is the audio thread's own copy, the one process() writes into. readPolyphony()
	//   refreshes it from buffer[][] every 1000 samples and then counts up bufferEpoch.
	// - To free a buffer, the UI thread first unpublishes it (sets buffer[][] to nullptr), then waits until
	//   bufferEpoch has counted up twice more: by then the audio thread has refreshed its copy since, and no
	//   longer writes into it.
	// Poly channel 1 of each input is allocated in the constructor and always kept, so a mono cable is
	// recorded from the start, also when there is no UI (headless, or on MetaModule while the Scope is not
	// on screen).
	std::atomic<ScopeBuffer*> buffer[4][16]{};
	ScopeBuffer* bufferAudio[4][16]{};
	std::atomic<uint32_t> bufferEpoch = {0};
	// UI thread only, see manageBuffers():
	ScopeBuffer* bufferRetired[4][16]{};  // unpublished, waiting to be freed
	uint32_t bufferRetiredEpoch[4][16]{}; // bufferEpoch right after it was unpublished
	bool bufferUnused[4][16]{};           // the cable has not had this poly channel since bufferUnusedSince
	uint32_t bufferUnusedSince[4][16]{};  // bufferEpoch when that started
	std::atomic<int> writeIndex = {0};
	std::atomic<int> triggerIndex = {0}; // last valid trigger
	std::atomic<int> lastTriggerIndex = {0};
	// The same three positions as running sample counts: how many samples had been written
	// when that position was written. So writeIndex == writeCount & BUFFER_MASK, and likewise for the others.
	// Why both: an index only says where in the ring buffer a sample is, not how long ago it was written,
	// because the ring wraps every BUFFER_SIZE samples. A count does say that: writeCount - triggerCount is
	// how many samples were written since the trigger, also when that is more than the buffer holds.
	// That is what tells us whether a sample is still in the buffer, see sampleInBuffer().
	// The counts are 32 bit, so they wrap after 2^32 samples (about 25 hours at 48khz).
	// That is harmless as long as they are only compared by subtracting them, never with < or >.
	std::atomic<uint32_t> writeCount = {0};        // count of the sample written next
	std::atomic<uint32_t> triggerCount = {0};      // count of the sample at triggerIndex
	std::atomic<uint32_t> lastTriggerCount = {0};  // count of the sample at lastTriggerIndex
	std::atomic<bool> recording = {false}; // We found trigger, we are now filling enough data into buffer to fill display.
	// These say that a trigger (or a fake trigger) exists at triggerIndex / lastTriggerIndex.
	// They do NOT say that its samples are still in the buffer: once the write head has gone a full
	// round past a trigger, its oldest samples get overwritten, one by one. The display checks that
	// per sample with sampleInBuffer(), so what is left of a capture can still be shown.
	std::atomic<bool> triggerValid = {false};       // triggerIndex is valid
	std::atomic<bool> prev_triggerValid = {false};       // lastTriggerIndex is valid
	std::atomic<bool> frozen = {false};
	bool freezePending = false;
	double period_s = 0.0; // time since last actual trigger event. Does not count up during freeze.
	std::atomic<int> samplesSinceTrigger = {0};  // samples since last trigger. Trigger as in, triggered outside holdoff durations.
	std::atomic<float> sampleRate = {44100.0f};
	std::atomic<float> holdoffTime_s = {0.0f};  // Remaining holdoff in seconds
	float autoTrigTimer_s = 0.0f;   // Time since we in AUTO saw a trigger
	int dspFrame = 1001; // 1000 of these and we do lights and controls.
	std::atomic<float> autoTimeFrequency_hz = {0.0f};
	float blinkPhase = 0.0f;
	float autoTimeKnob = AUTO_TIME_KNOB_OFF;// what getTimeDiv() uses. Follows autoTimeTarget when a sweep starts, see process()
	float autoTimeTarget = AUTO_TIME_KNOB_OFF;// what autoTime() last calculated from the measured frequency
	float trigFoundTimer = 0.0f; // Remaining time for trigger light and stats TRIGGER to be shown.
	bool trigSourceConnected = false; // the trigger source has a cable (set by triggerDetect, used by updateLights)
	std::atomic<int> triggerStatus = {TRIG_STATUS_SCANNING};// see TRIG_STATUS_SCANNING. Set by updateLights(), read by the tooltip
	float startupTimer = 0.1f;   // Swallow false triggers when Rack first starts
	std::atomic<bool> bufferFilled = {false}; // We wrapped the buffers at least once, so they has no garbage.
	DCBlocker dcBlockers[4][16];
	float lastSampleTime = 1.0f/44100.0f;
	// Set by onPortChange() when a cable is plugged into or pulled from a channel input. ScopeWidget::step()
	// clears it and only then looks for the cable's source, so it does not search the cables every frame.
	std::atomic<bool> inputCableChanged[4] = {};
	// Set by ScopeWidget::step() when it has tried to pick CV or audio for a channel (CV_AUTO_PICKED or
	// CV_AUTO_UNKNOWN): updateLights() then blinks that channel's CV light green or red for CV_AUTO_BLINK_S.
	// cvAutoBlink_s counts that down and cvAutoBlinkResult holds the colour (both audio thread only).
	std::atomic<int> cvAutoBlinkRequest[4] = {};
	float cvAutoBlink_s[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	int cvAutoBlinkResult[4] = {CV_AUTO_NONE, CV_AUTO_NONE, CV_AUTO_NONE, CV_AUTO_NONE};
	// for detecting freq:
	float prevTrigSignal = 0.0f;
	float prevFraction = 0.0f;
	// Where the trigger really was, between two samples. The trigger sample (triggerCount) is the first sample
	// past the threshold; the signal crossed it up to one sample earlier. triggerShift is how much earlier
	// (0 to 1 samples). The display moves the trace right by it, so the crossing is at the left edge in every
	// sweep. Without that, a high frequency trace, where a sample is many pixels wide, moved sideways by up to
	// a sample from sweep to sweep: the crossing falls at a different place between the samples each time.
	// 0 for a fake trigger (Auto timeout) and the rolled view.
	std::atomic<float> triggerShift = {0.0f};
	std::atomic<float> lastTriggerShift = {0.0f};// the same for lastTriggerCount
	// Auto mode has fake triggers, which are not triggers at all as far as the user is concerned: they only
	// mark where the rolled view starts (one screen back from the write head), when Auto has rolled after
	// a timeout. triggerCount is fake while triggerValid is false (it is only used to freeze the rolled
	// view). lastTriggerCount is fake when this is true: the rolled view became the previous trace when a
	// real trigger came. A fake trigger has no pre-trigger part and no marker: it is the start of the view.
	std::atomic<bool> lastTriggerFake = {false};
	// Nothing is written while frozen, so after an unfreeze the samples from before the freeze are followed
	// directly by the newer ones, as if the signal had gone on. Whatever shows the newest samples, rather than
	// a capture (Auto's rolled view, and X-Y and the stats when they have no capture), only shows those from
	// freshCount on, while freshActive is set: so it starts empty and fills with fresh samples, instead of
	// rolling on with the old ones and joining them to the new. Set by unfreeze(); cleared once a whole buffer
	// has been written since, so the count can't come round into it. See freshSamples().
	std::atomic<uint32_t> freshCount = {0};
	std::atomic<bool> freshActive = {false};
	float edgeShift = 0.0f;// audio thread: the same for the last edge triggerDetect() found
	// Audio thread: pre-trigger bookkeeping, see triggerResponse().
	uint32_t captureEndCount = 0;     // writeCount when the last capture ended: its first sample after the capture
	bool preTriggerFilled = false;    // enough samples since then to fill the part of the screen before a trigger
	static constexpr int PERIOD_HISTORY_SIZE = 16;
	double periodHistory[PERIOD_HISTORY_SIZE] = {};// the newest measured periods, a ring
	int periodHistoryIndex = 0;   // where the next period goes
	int periodHistoryCount = 0;   // how many are stored, up to PERIOD_HISTORY_SIZE
	bool periodHistoryChanged = false;// new periods since updateFrequency() last ran
	// false until an edge has been seen after a gap in the measurement (start, freeze, or changing source,
	// mode or edge): the time before that edge reaches back to an edge from before the gap, so it is not a
	// period of the signal.
	bool periodStartValid = false;

	std::atomic<int> polyCount[4]{};// Number of poly channels
    std::atomic<int> polyTrig[4]{};// Which poly channel is the trigger?
	// Which poly channels are visible? (Bitmask: Bit 0 = Ch 1, Bit 15 = Ch 16)
	// Default to 1 (Bit 0 high) so Channel 1 is visible by default.
	std::atomic<uint16_t> polyViewMask[4]{};


	// persisted
	bool autoTimeMode = false;
	std::atomic<int> trigMode = {TRIG_MODE_AUTO};
	bool trigEdge = TRIG_EDGE_RISE;
	bool showBaselines = false;
	bool showCenterline = false;
	bool showGrid = true;
	bool showScanline = true;
	std::atomic<int> grid = {GRID_8X20};// set from the UI thread, read by process() and the display
	int showStats = STATS_ONE;
	std::atomic<int> trigSource = {0}; // 0-3: Channel, 4: Ext
	std::atomic<int> autoTimePeriods = {3};
	std::atomic<int> triggerPosition = {TRIG_POS_LEFT};// see TRIG_POS_LEFT. Set from the UI thread, read by process() and the display
	// Per channel: draw for CV rather than audio (see ScopeDisplay::drawWaveform()). Toggled by the CV buttons
	// on the audio thread, and set by ScopeWidget::step() on the UI thread when it picks it from a cable's
	// source, hence atomic.
	std::atomic<bool> cvMode[4] = {};
	// Pick CV or audio from what a cable that gets plugged into a channel input comes from (see
	// ScopeWidget::step()). Set from the context menu. On for new modules, off in patches saved before it
	// existed, so these keep working as they did.
	std::atomic<bool> cvModeAuto = {true};
	std::atomic<bool> acCoupled[4]{};
	std::vector<int> xySourceX = {0, 2};
	std::vector<int> xySourceY = {1, 3};

	// controls
	bool autotimeBtn = false;
	bool freezeBtn = false;
	bool statsBtn = false;
	std::array<std::atomic<float>, 4> offset{};
	std::array<std::atomic<float>, 4> scale{};
	std::atomic<float> thresholdKnob = {0.0f};
	std::atomic<float> threshold2 = {0.1f};
	std::atomic<float> holdoffKnob = {-3.0f};


	Scope() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);

		// pos (a quarter of the 8 x 20 grid's horiz divs, due to X-Y sideways offset)
		configParam(POS_A_PARAM, -POS_KNOB_DIVS, POS_KNOB_DIVS, 0.0, "Channel A Pos", " Div");
		configParam(POS_B_PARAM, -POS_KNOB_DIVS, POS_KNOB_DIVS, 0.0, "Channel B Pos", " Div");
		configParam(POS_C_PARAM, -POS_KNOB_DIVS, POS_KNOB_DIVS, 0.0, "Channel C Pos", " Div");
		configParam(POS_D_PARAM, -POS_KNOB_DIVS, POS_KNOB_DIVS, 0.0, "Channel D Pos", " Div");

		// scale
		configSwitch(SCALE_A_PARAM, (float)SCALE_KNOB_MIN, (float)SCALE_KNOB_MAX, (float)SCALE_DEFAULT_KNOB, "Channel A Scale", scales);
		configSwitch(SCALE_B_PARAM, (float)SCALE_KNOB_MIN, (float)SCALE_KNOB_MAX, (float)SCALE_DEFAULT_KNOB, "Channel B Scale", scales);
		configSwitch(SCALE_C_PARAM, (float)SCALE_KNOB_MIN, (float)SCALE_KNOB_MAX, (float)SCALE_DEFAULT_KNOB, "Channel C Scale", scales);
		configSwitch(SCALE_D_PARAM, (float)SCALE_KNOB_MIN, (float)SCALE_KNOB_MAX, (float)SCALE_DEFAULT_KNOB, "Channel D Scale", scales);

		// Time
		configParam<TimeDivQuantity>(TIME_PARAM, TIME_KNOB_MIN, TIME_KNOB_MAX, -3.0f, "Time / Div", " s", 10.0f);
		configParam<HoldoffQuantity>(HOLDOFF_PARAM, HOLDOFF_KNOB_MIN, HOLDOFF_KNOB_MAX, -3.0f, "Trigger holdoff", " s", 10.0f);

		// Trigger
		configParam(TRIG_LEVEL_PARAM, -10.0f, 10.0f, 0.0f, "Trigger threshold", " V");
		configSwitch(TRIG_SOURCE_PARAM, 0.0f, 4.0f, 0.0f, "Trigger source", {"Channel A", "Channel B", "Channel C", "Channel D", "Ext. trigger"});
		configSwitch(TRIG_MODE_PARAM, 0.0f, 3.0f, 0.0f, "Trigger mode", {"Auto", "Norm", "Single", "X-Y"});
		configSwitch(TRIG_EDGE_PARAM, 0.0f, 1.0f, 0.0f, "Trigger on edge", {"Rising", "Falling"});
		configButton(FREEZE_PARAM, "Freeze");
		configButton(AUTO_TIME_PARAM, "Auto time");
		configButton(STATS_PARAM, "Cycle stats");
		for (int i = 0; i < 4; i++) {
			configButton(CV_OR_AUDIO_PARAM+i, "Toggle CV or audio input");
		}

		// inputs
		configInput(A_INPUT, "Channel A");
		configInput(B_INPUT, "Channel B");
		configInput(C_INPUT, "Channel C");
		configInput(D_INPUT, "Channel D");
		configInput(CV_TRIG_EXT_INPUT, "Ext. trigger");

		// outputs
		configOutput(CV_TRIG_OUTPUT, "Trigger (ignore freezes and holdoff)");

		// lights
		configLight<TriggerStatusLightInfo>(TRIG_SOURCE_LIGHT_RGB, "Trigger source");
		configLight(TRIG_MODE_AUTO_LIGHT, "Auto trigger");
		configLight(TRIG_MODE_NORM_LIGHT, "Norm trigger");
		configLight(TRIG_MODE_SOLO_LIGHT, "Single trigger");
		configLight(TRIG_MODE_XY_LIGHT, "X-Y (A-B and/or C-D)");
		configLight(TRIG_EDGE_RISE_LIGHT, "Trigger on rising edge");
		configLight(TRIG_EDGE_FALL_LIGHT, "Trigger on falling edge");
		configLight(FREEZE_LIGHT_RGB, "Freeze");
		configLight(AUTO_TIME_LIGHT, "Auto time");
		configLight(TRIG_FOUND_LIGHT, "Trigger found");
		for (int i = 0; i < 4; i++) {
			configLight(CV_OR_AUDIO_LIGHT_RGB + 3 * i, "Input is CV");
		}

		//configParam(DEBUG_1, 0.1f, 2.0f, STROKE_WAVE, "DEBUG STROKE", " px");
		//configParam(DEBUG_2, 100.0f, 255.0f, ALPHA_WAVE, "DEBUG ALPHA", " ");

		readControls();
		for (auto & filters : dcBlockers) {
			for (auto & filter : filters) {
				filter.cutoff_hz = 0.1f;
				filter.setSampleTime(lastSampleTime);
			}
		}
		for (int ch = 0; ch < 4; ch++) {
			polyCount[ch].store(0);
			polyTrig[ch].store(0);
			polyViewMask[ch].store(0xFFFF);

			// Allocate only poly channel 1 here. The UI thread allocates the others when a cable brings them,
			// see manageBuffers().
			ScopeBuffer* first = new ScopeBuffer();
			buffer[ch][0].store(first);
			bufferAudio[ch][0] = first;
			for (int poly = 1; poly < 16; poly++) {
				buffer[ch][poly].store(nullptr);
				bufferAudio[ch][poly] = nullptr;
			}

			scale[ch].store(getScale(SCALE_DEFAULT_KNOB));
		}
	}

	~Scope() override {
		for (int ch = 0; ch < 4; ch++) {
			for (int poly = 0; poly < 16; poly++) {
				// The engine no longer runs process() for us here, so nothing else uses them.
				delete buffer[ch][poly].load();
				delete bufferRetired[ch][poly];
			}
		}
	}

	void onReset(const ResetEvent& e) override {

		for (int c = 0; c < 4; c++) {
			cvModeTrig[c].reset();
			for (auto & filter : dcBlockers[c]) {
				filter.reset();
			}
			cvMode[c] = false;
			cvAutoBlinkRequest[c] = CV_AUTO_NONE;
			cvAutoBlink_s[c] = 0.0f;
			cvAutoBlinkResult[c] = CV_AUTO_NONE;
			acCoupled[c].store(false);
			polyViewMask[c].store(0xFFFF);
		}
		trigSchmitt.reset();
		trigPulse.reset();
		freezeBtnTrig.reset();
		autoTimeBtnTrig.reset();
		statsBtnTrig.reset();
		trigOutPulse.reset();

		triggerValid = false;
		prev_triggerValid = false;
		unfreeze();
		freezePending = false;
		period_s = 0.0;
		samplesSinceTrigger = 0;
		holdoffTime_s = 0.0f;
		autoTrigTimer_s = 0.0f;
		dspFrame = 1001;
		autoTimeFrequency_hz = 0.0f;
		blinkPhase = 0.0f;
		autoTimeKnob = AUTO_TIME_KNOB_OFF;
		autoTimeTarget = AUTO_TIME_KNOB_OFF;
		trigFoundTimer = 0.0f;

		startupTimer = 0.1f;

		autoTimeMode = false;
		trigSource = 0; // 0-3: Channel, 4: Ext
		trigMode = TRIG_MODE_AUTO;
		trigEdge = TRIG_EDGE_RISE;
		showBaselines = false;
		showCenterline = false;
		showGrid = true;
		showScanline = true;
		grid = GRID_8X20;
		showStats = STATS_ONE;
		autoTimePeriods = 3;
		triggerPosition = TRIG_POS_LEFT;
		cvModeAuto = true;// as a new module
		captureEndCount = writeCount.load();
		preTriggerFilled = false;

		prevTrigSignal = 0.0f;
		prevFraction = 0.0f;
		edgeShift = 0.0f;
		triggerShift = 0.0f;
		lastTriggerShift = 0.0f;
		lastTriggerFake = false;
		clearFreqHistory();
		periodStartValid = false;

		Module::onReset(e);
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "autoTimeMode", json_boolean(autoTimeMode));
		json_object_set_new(rootJ, "showStats", json_integer(showStats));
		json_object_set_new(rootJ, "showGrid", json_boolean(showGrid));
		json_object_set_new(rootJ, "showCenterline", json_boolean(showCenterline));
		json_object_set_new(rootJ, "showBaselines", json_boolean(showBaselines));
		json_object_set_new(rootJ, "showScanline", json_boolean(showScanline));
		json_object_set_new(rootJ, "grid", json_integer(grid.load()));
		json_object_set_new(rootJ, "autoTimePeriods", json_integer(autoTimePeriods));
		json_object_set_new(rootJ, "triggerPosition", json_integer(triggerPosition.load()));

		json_t* acdcJ = json_array();
		for (int i = 0; i < 4; i++) {
			json_array_append_new(acdcJ, json_boolean(acCoupled[i].load()));
		}
		json_object_set_new(rootJ, "acCoupling", acdcJ);

		json_t* modesJ = json_array();
		for (int i = 0; i < 4; i++) {
			json_array_append_new(modesJ, json_boolean(cvMode[i]));
		}
		json_object_set_new(rootJ, "renderModes", modesJ);
		json_object_set_new(rootJ, "cvModeAuto", json_boolean(cvModeAuto.load()));

		json_t* xyX = json_array();
		json_t* xyY = json_array();
		for (size_t i = 0; i < xySourceX.size(); i++) {
			json_array_append_new(xyX, json_integer(xySourceX[i]));
		}
		for (size_t i = 0; i < xySourceY.size(); i++) {
			json_array_append_new(xyY, json_integer(xySourceY[i]));
		}
		json_object_set_new(rootJ, "xySourceX", xyX);
		json_object_set_new(rootJ, "xySourceY", xyY);

		json_t* triggerPoly = json_array();
		for (size_t i = 0; i < 4; i++) {
			json_array_append_new(triggerPoly, json_integer(polyTrig[i].load()));
		}
		json_object_set_new(rootJ, "polyTrig", triggerPoly);

		json_t* viewPoly = json_array();
		for (size_t i = 0; i < 4; i++) {
			json_array_append_new(viewPoly, json_integer(polyViewMask[i].load()));
		}
		json_object_set_new(rootJ, "viewPoly", viewPoly);

		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* sJ = json_object_get(rootJ, "trigSource");
		if (sJ) {
			// backwards compat
			trigSource = int(json_integer_value(sJ));
			params[TRIG_SOURCE_PARAM].setValue(trigSource);
		}

		json_t* mJ = json_object_get(rootJ, "trigMode");
		if (mJ) {
			// backwards compat
			trigMode = int(json_integer_value(mJ));
			params[TRIG_MODE_PARAM].setValue(trigMode);
		}

		json_t* eJ = json_object_get(rootJ, "trigEdge");
		if (eJ) {
			// backwards compat
			trigEdge = json_is_true(eJ);
			params[TRIG_EDGE_PARAM].setValue(trigEdge==TRIG_EDGE_RISE?0.0f:1.0f);
		}

		json_t* aJ = json_object_get(rootJ, "autoTimeMode");
		if (aJ) autoTimeMode = json_is_true(aJ);

		json_t* stJ = json_object_get(rootJ, "showStats");
		if (stJ) {
			bool b = json_is_true(stJ);
			int i = int(json_integer_value(stJ));
			if (i == 0 && b) showStats = STATS_ONE;//backwards compat
			else showStats = i;
		}

		json_t* gJ = json_object_get(rootJ, "showGrid");
		if (gJ) showGrid = json_is_true(gJ);

		json_t* cJ = json_object_get(rootJ, "showCenterline");
		if (cJ) showCenterline = json_is_true(cJ);

		json_t* bJ = json_object_get(rootJ, "showBaselines");
		if (bJ) showBaselines = json_is_true(bJ);

		json_t* slJ = json_object_get(rootJ, "showScanline");
		if (slJ) showScanline = json_is_true(slJ);// absent in old patches: keep default (on)

		json_t* grJ = json_object_get(rootJ, "grid");
		// absent in old patches: 8 x 20, which is all they had. Unknown (newer) values also fall back to that.
		const int gridLoaded = grJ ? int(json_integer_value(grJ)) : GRID_8X20;
		grid = (gridLoaded >= 0 && gridLoaded < NUM_GRIDS) ? gridLoaded : GRID_8X20;

		json_t* pJ = json_object_get(rootJ, "autoTimePeriods");
		if (pJ) autoTimePeriods = int(json_integer_value(pJ));

		json_t* tpJ = json_object_get(rootJ, "triggerPosition");
		// absent in old patches: at the left edge, which is all they had. Unknown (newer) values fall back to that too.
		const int posLoaded = tpJ ? int(json_integer_value(tpJ)) : TRIG_POS_LEFT;
		triggerPosition = (posLoaded >= 0 && posLoaded < NUM_TRIG_POS) ? posLoaded : TRIG_POS_LEFT;

		json_t* acJ = json_object_get(rootJ, "acCoupled");
		if (acJ) {
			bool b = json_is_true(acJ);
			acCoupled[0].store(b);
			acCoupled[1].store(b);
			acCoupled[2].store(b);
			acCoupled[3].store(b);
		} else {
			json_t* modesJ = json_object_get(rootJ, "acCoupling");
			if (modesJ) {
				for (int i = 0; i < 4; i++) {
					const json_t* ac2J = json_array_get(modesJ, i);
					if (ac2J) acCoupled[i].store(json_is_true(ac2J));
				}
			}
		}

		json_t* modesJ = json_object_get(rootJ, "renderModes");
		if (modesJ) {
			for (int i = 0; i < 4; i++) {
				const json_t* cvJ = json_array_get(modesJ, i);
				if (cvJ) cvMode[i] = json_is_true(cvJ);
			}
		}

		json_t* autoJ = json_object_get(rootJ, "cvModeAuto");
		// absent in old patches: off, so they don't change how they work (see cvModeAuto)
		cvModeAuto = autoJ ? json_is_true(autoJ) : false;

		json_t* xyX = json_object_get(rootJ, "xySourceX");
		json_t* xyY = json_object_get(rootJ, "xySourceY");
		if (xyX && xyY) {
			size_t len = std::min(json_array_size(xyX), json_array_size(xyY));
			xySourceX.resize(len);
			xySourceY.resize(len);
			for (size_t i = 0; i < len; i++) {
				xySourceX[i] = json_integer_value(json_array_get(xyX, i));
				xySourceY[i] = json_integer_value(json_array_get(xyY, i));
			}
		}

		json_t* triggerPoly = json_object_get(rootJ, "polyTrig");
		if (triggerPoly) {
			for (size_t i = 0; i < 4; i++) {
				json_t* item = json_array_get(triggerPoly, i);
				if (item) polyTrig[i].store(json_integer_value(item));
			}
		}

		json_t* viewPoly = json_object_get(rootJ, "viewPoly");
		if (viewPoly) {
			for (size_t i = 0; i < 4; i++) {
				json_t* item = json_array_get(viewPoly, i);
				if (item) polyViewMask[i].store(json_integer_value(item));
			}
		}
	}

	void process(const ProcessArgs& args) override {

		/*
		// We need the scope to flatline when no signal is connected,
		// and we need the lights to not be stuck. And trigger CV out to work if ext. trigger is hooked up.
		if (!inputs[A_INPUT].isConnected() && !inputs[B_INPUT].isConnected() && !inputs[C_INPUT].isConnected() && !inputs[D_INPUT].isConnected()) {
			return;
		}
		*/

		if (lastSampleTime != args.sampleTime) {
			for (auto & filters : dcBlockers) {
				for (auto & filter : filters) {
					filter.setSampleTime(args.sampleTime);
				}
			}
		}
		lastSampleTime = args.sampleTime;

		sampleRate = args.sampleRate;

		float in = 0.0f;
		bool inConnected = false;// the trigger voice exists on a connected cable

		const bool isFrozen = frozen.load(std::memory_order_relaxed);
		if (!isFrozen) {
			period_s += args.sampleTime;
		}

		for (int c = 0; c < 4; c++) {
			const int activeChannels = std::max(1, polyCount[c].load(std::memory_order_relaxed));
			const bool isTrigChannel = (trigSource.load(std::memory_order_relaxed) == c);
			const bool isAC = acCoupled[c].load(std::memory_order_relaxed);

			int activeTrig = -1;
			if (isTrigChannel) {
				activeTrig = polyTrig[c].load(std::memory_order_relaxed);
			}

			for (int polyCh = 0; polyCh < activeChannels; polyCh++) {
				float val = inputs[A_INPUT + c].getPolyVoltage(polyCh);

				if (isAC) {
					val = dcBlockers[c][polyCh].process(val);
				}

				if (!isFrozen) {
					// bufferAudio, not buffer: see buffer for why
					if (bufferAudio[c][polyCh] != nullptr) {
						bufferAudio[c][polyCh]->samples[writeIndex.load(std::memory_order_relaxed)] = val;
					}
				}

				if (polyCh == activeTrig) {
					in = val;
					// polyCount is only updated every 1000 samples, so also check the cable itself.
					inConnected = polyCh < inputs[A_INPUT + c].getChannels();
				}
			}
		}

		const bool edgeFound = triggerDetect(args, in, inConnected);

		// Auto time: a new time/div is taken when a sweep starts (see triggerResponse()). Taken during a sweep, it
		// rescaled what was already drawn and moved where the sweep ends, 2-3 times per sweep while the
		// measurement settled. Taken when a sweep ended, it rescaled the finished capture on screen, which then
		// stayed like that through the holdoff. So a capture is only ever shown at the time/div it was drawn with.
		// At once when no capture is on screen (rolling, or nothing captured yet), and when auto time is turned off.
		if (!triggerValid.load(std::memory_order_relaxed) || autoTimeTarget > AUTO_TIME_KNOB_OFF - 1.0f) {
			autoTimeKnob = autoTimeTarget;
		}

		if (!frozen) {
			triggerResponse(args, edgeFound);
		}

		if (!isFrozen) {
			// std::memory_order_relaxed avoids a heavy CPU sync fence here
			const int currentWrite = (writeIndex.load(std::memory_order_relaxed)+1) & BUFFER_MASK;
			writeIndex.store(currentWrite,std::memory_order_relaxed);
			// Advance the running count together with the index, so writeIndex == writeCount & BUFFER_MASK.
			// Release: the samples written above are visible to the UI thread before the count that says they
			// are there. The display keeps block summaries worked out from them (see ScopeBuffer::block()), so
			// on a CPU that may reorder stores (ARM: MetaModule, Apple silicon) a stale sample would otherwise
			// stay in a summary for as long as the block is on screen, not just for one frame.
			writeCount.store(writeCount.load(std::memory_order_relaxed) + 1u, std::memory_order_release);
			if (currentWrite == 0) bufferFilled.store(true);

			// Here we used to set triggerValid / prev_triggerValid to false when the write head reached
			// triggerIndex / lastTriggerIndex again. That dropped the whole capture, although at that moment
			// only its first sample was about to be overwritten. With a screen nearly as long as the buffer,
			// that blanked the display right after the sweep, or switched Auto to rolling too early.
			// Now the display checks each sample with sampleInBuffer() instead.
		}

		blinkPhase += args.sampleTime * BLINK_HZ * 0.5f;
		if (blinkPhase >= 1.0f) blinkPhase -= 1.0f;

		dspFrame++;
		if (dspFrame > 1000) {
			dspFrame = 0;
			if (period_s > 3600.0) period_s = 0.0;
			if (freshActive && writeCount.load(std::memory_order_relaxed) - freshCount.load(std::memory_order_relaxed) >= uint32_t(BUFFER_SIZE)) {
				freshActive = false;// all samples in the buffer are from after the unfreeze now
			}
			readPolyphony();
			updateLights();
			readControls();
			updateFrequency();
			autoTime();
		}

		outputs[CV_TRIG_OUTPUT].setVoltage(trigOutPulse.process(args.sampleTime) ? 10.0f : 0.0f);
	}

	/*
	 * TODO:
	 *		Stats: Duty cycle %, period, pulse width, crest factor, rise time, fall time, overshoot, compare phase.
	 *
	 */

	bool triggerDetect(const ProcessArgs& args, const float in, const bool inConnected) {
		// Get trigger signal
		float trigSig = 0.0f;
		bool trigConnected = false;
		float hysteresis = TRIG_HYSTERESIS; // Default for Ext (100mV)
		if (trigSource < TRIG_SOURCE_EXT) {
			trigSig = in;
			trigConnected = inConnected;
			const float vPerDiv = scale[trigSource];
			if (vPerDiv > -0.5f && vPerDiv < 1.0f) {
				// We only scale it down. No reason it should ever get larger than 0.1V.
				hysteresis *= vPerDiv;
			}
		} else {
			trigSig = inputs[CV_TRIG_EXT_INPUT].getVoltage();
			trigConnected = inputs[CV_TRIG_EXT_INPUT].isConnected();
		}
		trigSourceConnected = trigConnected;

		float threshold = thresholdKnob.load(std::memory_order_relaxed);

		// Holdoff
		if (holdoffTime_s.load(std::memory_order_relaxed) > 0.0f) {
			// its fine that this counts down while being frozen, as unfreezing will reset it anyway.
			holdoffTime_s.store(holdoffTime_s.load(std::memory_order_relaxed) - args.sampleTime, std::memory_order_relaxed);
		}
		const bool holdoff_active = holdoffTime_s.load(std::memory_order_relaxed) > 0.0f;

		if (trigFoundTimer > 0.0f) {
			trigFoundTimer -= args.sampleTime;
		}

		// Schmitt-trigger processing
		// Invert input for falling edge
		// Hysteresis window: 0.1V x V/div
		float signal = trigSig;
		if (trigEdge == TRIG_EDGE_FALL) {
			signal = -signal;
			//hysteresis = -hysteresis;
			threshold2.store(threshold-hysteresis, std::memory_order_relaxed);
			threshold = -threshold;
		} else {
			threshold2.store(threshold+hysteresis, std::memory_order_relaxed);
		}
		bool edgeFound = false;
		if (trigConnected) {
			bool schmittState = trigSchmitt.process(signal, threshold, threshold+hysteresis);
			edgeFound = trigPulse.process(schmittState);
		} else {
			// No cable: the 0V an empty input reads is not a signal, so turning the
			// threshold knob across it must not trigger. Reset to uninitialized, so
			// plugging a cable in does not count as an edge either, only a real crossing does.
			trigSchmitt.reset();
			trigPulse.reset();
		}

		// Swallow fake initial edges while the module warms up
		if (startupTimer > 0.0f) {
			startupTimer -= args.sampleTime;
			edgeFound = false;
		}

		if (frozen) {
			// period_s does not count while frozen, so the first period after unfreezing would leave out
			// the frozen time: start measuring at the next edge instead.
			periodStartValid = false;
		}

		if (edgeFound) {
			if (!frozen) {
				// calculate trigger fractional index. Also in holdoff: every edge restarts period_s, so the
				// next period is measured from this edge, and must use this edge's fraction.
				float fraction = 0.0f;
				const float vDiff = signal - prevTrigSignal;
				if (std::abs(vDiff) > 0.0001f) {
					fraction = ((threshold + hysteresis) - prevTrigSignal) / vDiff;
					fraction = clamp(fraction, 0.0f, 1.0f);
				}
				const double exactPeriod_s = period_s - (1.0 - fraction) * args.sampleTime + (1.0 - prevFraction) * args.sampleTime;
				prevFraction = fraction;
				// fraction is where between the previous and this sample the threshold was crossed,
				// so the crossing was 1 - fraction samples before this sample. See triggerShift.
				edgeShift = 1.0f - fraction;
				if (!holdoff_active) {
					const bool periodValid = periodStartValid && exactPeriod_s < AUTO_TIME_PERIOD_MAX && exactPeriod_s > AUTO_TIME_PERIOD_MIN;
					if (periodValid) {
						addPeriod(exactPeriod_s);
					} else {
						//autoTimeFrequency_hz = 0.0f;
					}
					/* old integer sample based method:
					if (periodValid) {
						autoTimeFrequency_hz = (float)(1.0 / period_s);
					} else {
						//autoTimeFrequency_hz = 0.0f;
					}
					*/
					trigFoundTimer = TRIG_FOUND_TIMER;
				}
				period_s = 0.0;
				periodStartValid = true;// the next period starts at this edge
			}
			trigOutPulse.trigger();
		}
		prevTrigSignal = signal;
		return edgeFound;
	}

	void triggerResponse(const ProcessArgs& args, bool edgeFound) {

		float timePerDiv = getTimeDiv();
		float totalScreenTime = gridLayout().divsHoriz * timePerDiv;
		// One screen of samples. The part before the trigger (pre-trigger, see TRIG_POS_LEFT) is in the buffer
		// already when the trigger comes, so a sweep records only the rest: from the trigger to the right edge.
		// Plus SCREEN_EXTRA_SAMPLES, so the trace reaches the right edge (see there).
		// But at least 32, as always: on a screen of very few samples, sweeps would come very often.
		const int screen = screenSamples(timePerDiv);
		const int pre = preTriggerSamples(timePerDiv);
		const int samplesToRecord = std::max(screen + SCREEN_EXTRA_SAMPLES - pre, 32);

		bool holdoff_active = holdoffTime_s > 0.0f;

		if (recording.load(std::memory_order_relaxed)) {
			// Recording
			// We have triggered, now we fill the buffer for the rest of the display
			samplesSinceTrigger.fetch_add(1, std::memory_order_relaxed);

			if (samplesSinceTrigger >= samplesToRecord) {
				// buffer full
				recording.store(false);
				// The next capture's pre-trigger part must start after this capture, see below.
				captureEndCount = writeCount.load(std::memory_order_relaxed);
				preTriggerFilled = false;

				// Set holdoff
				float hKnob = holdoffKnob.load(std::memory_order_relaxed);
				holdoffTime_s.store(hKnob > HOLDOFF_ZERO_S?hKnob:0.0f, std::memory_order_relaxed);

				if (trigMode == TRIG_MODE_SOLO || freezePending) {
					frozen = true;
					freezePending = false;
				}
			}
		} else {
			// scanning for trigger
			// Pre-trigger: the part of the screen before a trigger shows the samples before it. They must
			// all be from after the previous capture: that capture is still drawn right of the scanline
			// during the next sweep, and the two would overlap (the previous one cut short at the new one's
			// start). So, as hardware scopes do, accept a trigger only once that many samples have come in
			// since the capture ended. With the trigger at the left edge (pre is 0) that is at once.
			// Latched, so it can't flip back when the counts wrap (after 25 hours at 48 kHz).
			// It is for the next sweep, at the time/div that sweep will have: auto time may change it as the sweep
			// starts (see process()).
			const int preNext = preTriggerSamples(timeDivFor(autoTimeTarget));
			if (!preTriggerFilled && uint32_t(writeCount.load(std::memory_order_relaxed) - captureEndCount) >= uint32_t(preNext)) {
				preTriggerFilled = true;
			}
			if (!holdoff_active) {
				if (edgeFound && preTriggerFilled) {
					// switch to recording
					// What is on screen now becomes the previous capture: the display keeps drawing it
					// right of the scanline while the new sweep fills in from the left.
					if (triggerValid.load(std::memory_order_relaxed)) {
						// A capture is on screen: it starts at the current trigger.
						// (each shift and fake flag is stored before its count, see triggerShift.store() below)
						lastTriggerShift.store(triggerShift.load(std::memory_order_relaxed));
						lastTriggerFake.store(false);
						lastTriggerIndex.store(triggerIndex.load(std::memory_order_relaxed));
						lastTriggerCount.store(triggerCount.load(std::memory_order_relaxed));
						prev_triggerValid.store(true);
					} else if (trigMode == TRIG_MODE_AUTO) {
						// Auto was rolling: the screen shows the last screen-length of samples, ending at the
						// write head. So that view starts one screen back. Using that as a fake previous trigger
						// (see lastTriggerFake) keeps the rolled view right of the scanline, instead of going blank.
						const uint32_t rollStart = writeCount.load(std::memory_order_relaxed) - uint32_t(screen);
						lastTriggerShift.store(0.0f);// the rolled view is drawn on the sample grid
						lastTriggerFake.store(true);
						lastTriggerIndex.store(int(rollStart & BUFFER_MASK));
						lastTriggerCount.store(rollStart);
						prev_triggerValid.store(true);
					} else {
						// Norm/Single with nothing captured yet (start, or mode/source just changed).
						prev_triggerValid.store(false);
					}
					// The new sweep takes the newest auto time time/div (see process()). From the next sample on,
					// samplesToRecord is worked out with it.
					autoTimeKnob = autoTimeTarget;
					// The new trigger is the sample written in this process() call, at writeIndex / writeCount.
					// The shift before the count: the display reads the counts first and the shifts after, so it
					// can't get a new count with an old shift. (The other way round it can, for one frame, if a
					// trigger comes in between: then the trace is less than a sample off for that frame.)
					triggerShift.store(edgeShift);
					triggerIndex.store(writeIndex.load(std::memory_order_relaxed));
					triggerCount.store(writeCount.load(std::memory_order_relaxed));
					triggerValid.store(true);
					samplesSinceTrigger.store(0, std::memory_order_relaxed);
					recording.store(true);
					autoTrigTimer_s = 0.0f;
				}

				autoTrigTimer_s += args.sampleTime;
				// If no trigger for screen time, force update

				// 25Hz = 0.04s
				// TRIG_AUTO_MIN_TIMEOUT prevents the CPU from going hot on extremely fast time
				// TRIG_AUTO_MAX_TIMEOUT prevents user on very slow time to think the scope got stuck doing nothing.
				float timeout = clamp(totalScreenTime, TRIG_AUTO_MIN_TIMEOUT, TRIG_AUTO_MAX_TIMEOUT);

				if (autoTimeFrequency_hz > 0.01f) {
					float knownPeriod = 1.0f / autoTimeFrequency_hz;
					// If the known period is longer than the screen time, use the period as the timeout
					if (knownPeriod > timeout) {
						timeout = knownPeriod;
					}
				}

				// tiny buffer so we don't preempt a valid trigger that is just beyond the screen
				timeout *= 1.05f;

				//timeout = std::min(TRIG_AUTO_MAX_TIMEOUT, timeout);

				if (autoTrigTimer_s > timeout) {

					// The frequency history is kept: a signal slower than the screen times out between its
					// edges, and clearing here made it never get measured. A pause in the signal can't
					// spoil the readout either, see updateFrequency().

					if (trigMode == TRIG_MODE_AUTO || trigMode == TRIG_MODE_XY) {
						// Force rolling trigger
						// (each shift is stored before its count, see triggerShift in the trigger code above)
						lastTriggerShift.store(triggerShift.load(std::memory_order_relaxed));
						lastTriggerIndex.store(triggerIndex.load(std::memory_order_relaxed));
						lastTriggerCount.store(triggerCount.load(std::memory_order_relaxed));
						setFakeTriggerAtRolledView(screen);
						recording.store(false);
						triggerValid.store(false);
						prev_triggerValid.store(false);
						samplesSinceTrigger.store(0, std::memory_order_relaxed);

						if (freezePending) {
							frozen.store(true);
							freezePending = false;
						}
					}
					autoTrigTimer_s = 0.0f;
				}
			}
		}
	}

	/// Makes the current trigger a fake one (see lastTriggerFake) at the start of Auto's rolled view: one
	/// screen back from the write head, which is where the display draws it from. A freeze then shows what was
	/// on screen. Index and count are set together, so they describe the same sample.
	void setFakeTriggerAtRolledView(const int screen) {
		triggerShift.store(0.0f);// before the count, see triggerShift
		const uint32_t fakeTrigger = writeCount.load(std::memory_order_relaxed) - uint32_t(screen);
		triggerIndex.store(int(fakeTrigger & BUFFER_MASK));//only used for freezing.
		triggerCount.store(fakeTrigger);
	}

	/// Audio thread (or with the engine stopped): ends a freeze, if frozen. See freshCount.
	void unfreeze() {
		if (!frozen) return;
		frozen = false;
		const uint32_t now = writeCount.load(std::memory_order_relaxed);
		freshCount.store(now);
		freshActive.store(true);// after the count, so whoever sees it set sees the count too
		// The next capture's pre-trigger part must be fresh as well (see preTriggerFilled).
		captureEndCount = now;
		preTriggerFilled = false;
	}

	/// UI thread: how many of the newest samples (up to the write count countWriteNow, read at the start of the
	/// frame) may be shown together, as they are all from after the last unfreeze. See freshCount.
	uint32_t freshSamples(const uint32_t countWriteNow) const {
		if (!freshActive.load()) return uint32_t(BUFFER_SIZE);
		const int32_t n = int32_t(countWriteNow - freshCount.load());
		return n <= 0 ? 0u : std::min(uint32_t(n), uint32_t(BUFFER_SIZE));
	}

	/// Rack calls this when a cable is plugged into or pulled from one of our ports: on the thread that changed
	/// the cable (normally the UI thread), with the engine locked. Also for each cable while a patch loads, after
	/// dataFromJson(). Only noted here, see inputCableChanged.
	void onPortChange(const PortChangeEvent& e) override {
		if (e.type == Port::INPUT && e.portId >= A_INPUT && e.portId <= D_INPUT) {
			inputCableChanged[e.portId - A_INPUT] = true;
		}
		Module::onPortChange(e);
	}

	void clearFreqHistory() {
		for (int i = 0; i < PERIOD_HISTORY_SIZE; i++) periodHistory[i] = 0.0;
		periodHistoryIndex = 0;
		periodHistoryCount = 0;
		periodHistoryChanged = false;
	}

	/// A measured period between two edges: store it. The frequency readout is worked out from the stored
	/// periods in updateFrequency(), every 1000 samples, as that sorts.
	void addPeriod(const double p) {
		periodHistory[periodHistoryIndex] = p;
		periodHistoryIndex = (periodHistoryIndex + 1) % PERIOD_HISTORY_SIZE;
		if (periodHistoryCount < PERIOD_HISTORY_SIZE) periodHistoryCount++;
		periodHistoryChanged = true;
	}

	/// How many of the newest periods the frequency readout looks at, for a signal of this period.
	/// Fewer for slow signals, so the readout still follows them within a few periods.
	static int historyDepthFor(double period_s) {
		if (period_s > 0.2) return 3;   // Slower than 5 Hz: the newest three
		if (period_s > 0.05) return 4;  // Slower than 20 Hz: fast average
		return PERIOD_HISTORY_SIZE;
	}

	/// Median of the newest n stored periods (n <= periodHistoryCount). With an even n, the mean of the middle two.
	double medianOfNewest(const int n) const {
		double sorted[PERIOD_HISTORY_SIZE];
		for (int i = 0; i < n; i++) {
			// insertion sort, n is at most 16
			const double p = periodHistory[(periodHistoryIndex - 1 - i + PERIOD_HISTORY_SIZE) % PERIOD_HISTORY_SIZE];
			int j = i;
			while (j > 0 && sorted[j - 1] > p) {
				sorted[j] = sorted[j - 1];
				j--;
			}
			sorted[j] = p;
		}
		return (n % 2) ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
	}

	/// Works out autoTimeFrequency_hz from the stored periods, if new ones came in.
	/// It averages the periods close to their median, not all of them: a single odd period (a missed or extra
	/// edge, or the time across a pause in the signal) then has no effect at all, and when the frequency
	/// changes, the readout switches in one step once most periods are new, instead of walking there.
	/// A signal whose periods vary a lot (a rhythm) reads as its median period, which stays put.
	void updateFrequency() {
		if (!periodHistoryChanged || periodHistoryCount == 0) return;
		periodHistoryChanged = false;
		// Which depth to use: decided by the median of the newest three, so one odd period can't decide it.
		const int depth = std::min(historyDepthFor(medianOfNewest(std::min(3, periodHistoryCount))), periodHistoryCount);
		const double median = medianOfNewest(depth);
		double sumPeriod = 0.0;
		int validCounts = 0;
		for (int i = 0; i < depth; i++) {
			const double p = periodHistory[(periodHistoryIndex - 1 - i + PERIOD_HISTORY_SIZE) % PERIOD_HISTORY_SIZE];
			if (std::abs(p / median - 1.0) <= 0.2) {// within 20 % of the median
				sumPeriod += p;
				validCounts++;
			}
		}
		// No period near the median: the periods fall in two far apart groups (a rhythm). Use the median.
		const double period = validCounts > 0 ? sumPeriod / validCounts : median;
		autoTimeFrequency_hz = float(1.0 / period);
	}

	void autoTime() {
		if (autoTimeMode && autoTimeFrequency_hz > 0.01f) {
			// Time since last trigger
			double period = 1.0/autoTimeFrequency_hz;

			// Calculate ideal time/div to show 3 periods
			// 3 periods fill 1 screen
			double targetTimePerDiv_s = (period * double(autoTimePeriods)) / gridLayout().divsHoriz;

			// clamp to prevent log(0)
			if (targetTimePerDiv_s < 1e-5) targetTimePerDiv_s = 1e-5;
			autoTimeTarget = std::log10((float)targetTimePerDiv_s);
		} else {
			autoTimeTarget = AUTO_TIME_KNOB_OFF;
		}
	}

	float getTimeDiv() {
		return timeDivFor(autoTimeKnob);
	}

	/// The time/div for this auto time value (see autoTimeKnob), or the knob's when it is AUTO_TIME_KNOB_OFF.
	float timeDivFor(const float autoKnob) {
		float timePerDiv;
		if (autoKnob > AUTO_TIME_KNOB_OFF - 1.0f) {
			// auto time have not set a time/div, so we read knob
			timePerDiv = std::pow(10.f, params[TIME_PARAM].getValue());
		} else {
			timePerDiv = std::pow(10.f, autoKnob);
		}
		// Applies to knob and auto time alike. TimeDivQuantity shows the knob capped too.
		return std::min(timePerDiv, maxTimeDiv());
	}

	// Slowest time/div at which one screen still fits in the buffer.
	// Longer screens can't be drawn: the sweep would stop part way, and Norm would blank right after.
	// At 44.1 and 48 kHz the 8 x 20 grid fits beyond the knob's 1 s/div, so there the knob is not capped.
	float maxTimeDiv(int forGrid) const {
		const float divsHoriz = gridLayouts[clamp(forGrid, 0, NUM_GRIDS - 1)].divsHoriz;
		return float(BUFFER_SIZE - BUFFER_GUARD) / (divsHoriz * sampleRate.load(std::memory_order_relaxed));
	}

	// Can the display use the sample with running count 'pos'? That is: has it been written, and not
	// been overwritten yet? (see writeCount for what a running count is)
	// countWriteNow and filled: writeCount and bufferFilled, read once at the start of a frame by the
	// UI thread, so the whole frame uses the same snapshot.
	static bool sampleInBuffer(uint32_t pos, uint32_t countWriteNow, bool filled) {
		// How many samples ago 'pos' was written. 1 is the newest sample.
		// 0 or less: not written yet, such as past the end of a sweep that is still recording.
		// Subtracting the unsigned counts and casting to signed gives the right answer even when
		// the counts have wrapped around 2^32.
		const int32_t age = int32_t(countWriteNow - pos);
		// The oldest sample the display may use: everything up to BUFFER_GUARD short of the buffer
		// size (see BUFFER_GUARD). Before the buffer has filled once, only what has been written.
		const int32_t oldest = filled ? (BUFFER_SIZE - BUFFER_GUARD) : std::min(int32_t(countWriteNow), int32_t(BUFFER_SIZE - BUFFER_GUARD));
		return age >= 1 && age <= oldest;
	}

	/// UI thread: adds to mm the samples of buffer b with sample offsets from 'from' up to (not including) 'to',
	/// counted from the sample with count firstCount. Only samples still in the buffer (see sampleInBuffer()).
	/// Exact and cheap: a block or big block (see BLOCK_SIZE) that lies wholly in the range and is wholly in
	/// the buffer is read from its summary (ScopeBuffer::block()); the rest (the ends of the range, or a block
	/// the write head is in or that is partly overwritten) sample by sample. Each sample is so counted once,
	/// and only in its range.
	static void scanMinMax(const ScopeBuffer& b, const uint32_t firstCount, const int from, const int to,
	                       const uint32_t countWriteNow, const bool filled, MinMax& mm) {
		if (to <= from) return;
		if (sampleInBuffer(firstCount + uint32_t(from), countWriteNow, filled) && sampleInBuffer(firstCount + uint32_t(to - 1), countWriteNow, filled)) {
			// The usual case: the whole range is in the buffer (its first and last sample are, and it is one
			// run of samples), so every block in it is complete, and nothing needs checking one by one.
			// From both ends inward: single samples up to a block boundary, blocks up to a big block boundary,
			// and big blocks in the middle.
			int o = from;
			uint32_t count = firstCount + uint32_t(from);// wraps right for a negative from too
			for (; o < to && (count & BLOCK_MASK) != 0; o++, count++) {
				mm.add(b.samples[count & BUFFER_MASK], o);
			}
			for (; to - o >= BLOCK_SIZE && (count & BIG_BLOCK_MASK) != 0; o += BLOCK_SIZE, count += BLOCK_SIZE) {
				addBlock(b.block(count), o, mm);
			}
			for (; to - o >= BIG_BLOCK_SIZE; o += BIG_BLOCK_SIZE, count += BIG_BLOCK_SIZE) {
				addBlock(b.bigBlock(count), o, mm);
			}
			for (; to - o >= BLOCK_SIZE; o += BLOCK_SIZE, count += BLOCK_SIZE) {
				addBlock(b.block(count), o, mm);
			}
			for (; o < to; o++, count++) {
				mm.add(b.samples[count & BUFFER_MASK], o);
			}
			return;
		}
		// Part of the range is not in the buffer (overwritten, or not written yet): check as we go.
		int o = from;
		while (o < to) {
			const uint32_t count = firstCount + uint32_t(o);
			if ((count & BLOCK_MASK) == 0 && to - o >= BLOCK_SIZE
			    && sampleInBuffer(count, countWriteNow, filled) && sampleInBuffer(count + BLOCK_MASK, countWriteNow, filled)) {
				addBlock(b.block(count), o, mm);
				o += BLOCK_SIZE;
			} else {
				if (sampleInBuffer(count, countWriteNow, filled)) {
					mm.add(b.samples[count & BUFFER_MASK], o);
				}
				o++;
			}
		}
	}

	/// Adds a block's summary to mm, the block starting at sample offset o.
	static void addBlock(const BlockSummary& block, const int o, MinMax& mm) {
		// in the order they came, so mm keeps where each is the first time
		if (block.minPos <= block.maxPos) {
			mm.add(block.minV, o + block.minPos);
			mm.add(block.maxV, o + block.maxPos);
		} else {
			mm.add(block.maxV, o + block.maxPos);
			mm.add(block.minV, o + block.minPos);
		}
	}

	float maxTimeDiv() const {
		return maxTimeDiv(grid.load(std::memory_order_relaxed));
	}

	const GridLayout& gridLayout() const {
		return gridLayouts[clamp(grid.load(std::memory_order_relaxed), 0, NUM_GRIDS - 1)];
	}

	/// A capture has this many samples more than screenSamples(), so its trace reaches the right edge. The
	/// screen ends up to a sample after screenSamples() (which is rounded down), the trace may be drawn up to
	/// a sample left of the sample grid (see preTriggerSamples()), and the line needs the sample past the edge:
	/// counted from the capture's first sample (offset 0), up to offset screenSamples() + 2.
	/// With few samples on the screen, one missing sample left a gap of tens of pixels at the right.
	static constexpr int SCREEN_EXTRA_SAMPLES = 3;

	/// How many samples one screen holds at this time/div: what a sweep covers.
	/// Both threads use this, so process() and the display agree on it to the sample.
	/// (Can be very few: Auto time on a 9 kHz signal makes it 16. The display draws nothing below 2.)
	int screenSamples(const float timePerDiv) const {
		const float totalScreenTime = gridLayout().divsHoriz * timePerDiv;
		return clamp(int(totalScreenTime * sampleRate.load(std::memory_order_relaxed)), 2, BUFFER_SIZE);
	}

	/// Where the trigger is, as a part of the screen width (see TRIG_POS_LEFT): 0, 2 divisions, or half.
	float preTriggerFraction() const {
		if (trigMode.load(std::memory_order_relaxed) == TRIG_MODE_XY) return 0.0f;
		switch (triggerPosition.load(std::memory_order_relaxed)) {
			case TRIG_POS_2DIV: return 2.0f / gridLayout().divsHoriz;
			case TRIG_POS_HALF: return 0.5f;
			default: return 0.0f;
		}
	}

	/// How many samples of the screen come before the trigger at this time/div, not rounded: the display draws
	/// the threshold crossing exactly that far in, so it is at exactly 2 divisions or 50% whatever the time/div.
	double preTriggerExact(const float timePerDiv) const {
		return double(preTriggerFraction()) * double(gridLayout().divsHoriz * timePerDiv * sampleRate.load(std::memory_order_relaxed));
	}

	/// The same in whole samples, rounded up: a capture starts this many samples before its trigger, so its
	/// first sample is at or left of the screen's left edge. Both threads use this, so they agree on it.
	/// (Rounded to the nearest sample instead, the trigger moved by up to a sample from sweep to sweep, a lot
	/// when there are few samples on the screen: auto time on a high note changes time/div slightly each sweep.)
	int preTriggerSamples(const float timePerDiv) const {
		const double exact = preTriggerExact(timePerDiv);
		return exact > 0.0 ? int(std::ceil(exact)) : 0;
	}

	void readPolyphony() {
		for (int ch = 0; ch < 4; ch++) {
			int chCount = inputs[A_INPUT + ch].getChannels();
			polyCount[ch].store(chCount);
			if (chCount > 0 && polyTrig[ch].load() >= chCount) {
				polyTrig[ch].store(0);
			}
		}
		// Take over the buffers the UI thread has published (see buffer). The UI thread allocates a buffer
		// for each poly channel a cable brings, see manageBuffers(). Until it has, that channel is not recorded.
		// The atomics use the default (sequentially consistent) order: the UI thread relies on this load
		// coming after the count up before it, see manageBuffers(). That is 64 loads every 1000 samples.
		for (int ch = 0; ch < 4; ch++) {
			for (int poly = 0; poly < 16; poly++) {
				bufferAudio[ch][poly] = buffer[ch][poly].load();
			}
		}
		// From now on we no longer write into any buffer the UI thread unpublished before the loads above.
		bufferEpoch.fetch_add(1);
	}

	/// UI thread only: called every frame by the display (ScopeDisplay::step()). See buffer for who owns what.
	/// Allocates a buffer for each poly channel a cable brings, and frees the buffers of poly channels no
	/// cable has brought for a while. Poly channel 1 is never freed.
	void manageBuffers() {
		// Zeroing a new buffer takes a moment (4 MB, 1 MB on MetaModule), so a 16 channel cable gets its
		// buffers over a few frames instead of in one long frame.
		static constexpr int ALLOCATIONS_PER_FRAME = 4;
		// A poly channel the cable no longer has keeps its buffer about 2 s, so a cable that drops channels for
		// a moment does not lose their history. Timed in audio time, by bufferEpoch (one count per 1000
		// samples), not in UI frames: the frame rate is a user setting in Rack.
		const uint32_t keepEpochs = uint32_t(2.0f * sampleRate.load(std::memory_order_relaxed) / 1000.0f);
		const uint32_t epochNow = bufferEpoch.load();

		int allocations = 0;
		for (int ch = 0; ch < 4; ch++) {
			const int channels = polyCount[ch].load(std::memory_order_relaxed);
			for (int poly = 0; poly < 16; poly++) {
				// Free a buffer unpublished earlier, once the audio thread has let go of it: bufferEpoch has
				// counted up twice since. The first count up may belong to a refresh that loaded the pointer
				// before we unpublished it; the second refresh started after, so it loaded nullptr.
				if (bufferRetired[ch][poly] != nullptr && uint32_t(bufferEpoch.load() - bufferRetiredEpoch[ch][poly]) >= 2u) {
					delete bufferRetired[ch][poly];
					bufferRetired[ch][poly] = nullptr;
				}

				ScopeBuffer* b = buffer[ch][poly].load(std::memory_order_relaxed);// only this thread stores it
				if (poly < channels) {
					bufferUnused[ch][poly] = false;
					if (b == nullptr && allocations < ALLOCATIONS_PER_FRAME) {
						// Zeroed, so the part of the screen from before this channel existed shows 0 V.
						buffer[ch][poly].store(new ScopeBuffer());
						allocations++;
					}
				} else if (b != nullptr && poly > 0 && bufferRetired[ch][poly] == nullptr && !frozen.load(std::memory_order_relaxed)) {
					// Not while frozen: what is frozen must stay, also if the cable comes back with more channels.
					if (!bufferUnused[ch][poly]) {
						bufferUnused[ch][poly] = true;
						bufferUnusedSince[ch][poly] = epochNow;
					} else if (uint32_t(epochNow - bufferUnusedSince[ch][poly]) >= keepEpochs) {
						// Unpublish, then note bufferEpoch. Both are sequentially consistent, so the load can't
						// happen before the store (see readPolyphony()). Not epochNow: that was read before.
						buffer[ch][poly].store(nullptr);
						bufferRetired[ch][poly] = b;
						bufferRetiredEpoch[ch][poly] = bufferEpoch.load();
						bufferUnused[ch][poly] = false;
					}
				}
			}
		}
	}

	/// The buffer of an input's poly channel for drawing, or nullptr if it has none (yet).
	/// UI thread only: buffers are only freed on that thread, so it stays valid for the whole frame.
	const ScopeBuffer* displayBuffer(int ch, int poly) const {
		return buffer[ch][poly].load(std::memory_order_relaxed);
	}

	void readControls() {
		const int sourceBtn = (int)std::round(params[TRIG_SOURCE_PARAM].getValue());
		const int trigModeKnob = (int)std::round(params[TRIG_MODE_PARAM].getValue());
		const int trigEdgeBtn = (int)std::round(params[TRIG_EDGE_PARAM].getValue());
		freezeBtn = (bool)params[FREEZE_PARAM].getValue();
		autotimeBtn = (bool)params[AUTO_TIME_PARAM].getValue();
		statsBtn = (bool)params[STATS_PARAM].getValue();
		float triggerThreshold = params[TRIG_LEVEL_PARAM].getValue();
		if (thresholdKnob != triggerThreshold) clearFreqHistory();
		thresholdKnob = triggerThreshold;
		holdoffKnob = std::pow(10.f,params[HOLDOFF_PARAM].getValue());
		for (int ch = 0; ch < 4; ch++) {
			offset[ch] = params[POS_A_PARAM + ch].getValue();
			float kn = params[SCALE_A_PARAM + ch].getValue();
			if (kn > -0.5f) {
				scale[ch] = getScale(int(std::round(kn)));
			} else {
				scale[ch] = -1.0f;
			}
			bool cvModeBtn = (bool)params[CV_OR_AUDIO_PARAM + ch].getValue();
			if (cvModeTrig[ch].process(cvModeBtn)) {
				cvMode[ch] = !cvMode[ch];
				cvAutoBlink_s[ch] = 0.0f;// the user decided: show it at once
			}
		}

		// time knob we skip here

		if (sourceBtn != trigSource) {
			trigSource = sourceBtn;
			autoTimeFrequency_hz = 0.0f;
			prev_triggerValid = false;
			triggerValid = false;
			holdoffTime_s = 0.0f;// stop holdoff when switching source.
			recording = false;
			clearFreqHistory();
			periodStartValid = false;// the last edge was on the other source
		}
		if (trigModeKnob != trigMode) {
			trigMode = trigModeKnob;
			if (trigMode == TRIG_MODE_XY) unfreeze();
			prev_triggerValid = false;
			triggerValid = false;
			holdoffTime_s = 0.0f;// stop holdoff when switching mode.
			recording = false;
			clearFreqHistory();
			periodStartValid = false;
		}
		if ((trigEdgeBtn == 0 && trigEdge == TRIG_EDGE_FALL) || (trigEdgeBtn == 1 && trigEdge == TRIG_EDGE_RISE)) {
			trigEdge = trigEdgeBtn == 1?TRIG_EDGE_FALL:TRIG_EDGE_RISE;
			clearFreqHistory();
			periodStartValid = false;// the last edge was the other polarity, half a period off
		}
		if (autoTimeBtnTrig.process(autotimeBtn)) {
			autoTimeMode = !autoTimeMode;
		}
		if (trigMode == TRIG_MODE_XY) {
			/*
			autoTimeMode = false;
			lastTriggerIndex = 0;
			triggerIndex = 0;
			autoTimeFrequency_hz = 0.0f;
			recording = false;
			triggerValid = false;
			prev_triggerValid = false;
			*/
			freezePending = false;
		}
		if (freezeBtnTrig.process(freezeBtn)) {
			if (freezePending || frozen) {
				if (frozen) holdoffTime_s = 0.0f;
				unfreeze();
				freezePending = false;
			} else if (trigMode == TRIG_MODE_XY) {
				// In lissajous we freeze instantly
				freezePending = false;
				frozen = true;
			} else if (trigMode == TRIG_MODE_AUTO && !triggerValid && !recording) {
				// Auto is rolling: there is no sweep to finish, the screen just shows the newest samples. So freeze
				// that at once. (Pending, it waited for the next Auto timeout, so it kept rolling for up to a screen.)
				// The frozen display is drawn from the fake trigger, so put that where the rolled view starts now.
				setFakeTriggerAtRolledView(screenSamples(getTimeDiv()));
				freezePending = false;
				frozen = true;
			} else {
				freezePending = true;
			}
		}
		if (statsBtnTrig.process(statsBtn)) {
			showStats++;
			if (showStats > STATS_ALL) showStats = STATS_OFF;
		}
	}

	static float getRed(int ch) {
		switch (ch) {
			case 0: return 0.9f;
			case 1: return 1.0f;
			case 2: return 0.0f;//0.2f;
			case 3: return 0.0f;//0.2f;
			default: return 0.0f;
		}
	}

	static float getGreen(int ch) {
		switch (ch) {
			case 0: return 0.8f;
			case 1: return 0.0f;//0.2f;
			case 2: return 0.8f;
			case 3: return 0.0f;//0.6f;
			default: return 0.0f;
		}
	}

	static float getBlue(int ch) {
		switch (ch) {
			case 0: return 0.0f;//0.2f;
			case 1: return 0.0f;//0.2f;
			case 2: return 0.0f;//0.2f;
			case 3: return 1.0f;
			default: return 0.0f;
		}
	}

	void updateLights() {
		float trigFoundBrightness = 0.0f;
		if (trigFoundTimer > 0.0f) {
			trigFoundBrightness = 1.0f;
		} else {
			trigFoundBrightness = 0.0f;
		}
		lights[TRIG_FOUND_LIGHT].setBrightness(trigFoundBrightness);

		// What the trigger is doing, first match wins. The light and its tooltip both go by this.
		int status;
		if (frozen) {
			status = TRIG_STATUS_FROZEN;
		} else if (recording) {
			status = TRIG_STATUS_CAPTURING;
		} else if (!trigSourceConnected) {
			status = TRIG_STATUS_NO_CABLE;
		} else if (holdoffTime_s > 0) {
			status = TRIG_STATUS_HOLDOFF;
		} else if (!preTriggerFilled && preTriggerSamples(timeDivFor(autoTimeTarget)) > 0) {
			// (With the trigger at the left edge, preTriggerFilled is only false within a sample: see triggerResponse().)
			status = TRIG_STATUS_PRE_FILL;
		} else if (!triggerValid && (trigMode == TRIG_MODE_AUTO || trigMode == TRIG_MODE_XY)) {
			status = TRIG_STATUS_ROLLING;
		} else {
			status = TRIG_STATUS_SCANNING;
		}
		triggerStatus.store(status, std::memory_order_relaxed);

		float blinkBrightness = 1.0f;
		switch (status) {
			case TRIG_STATUS_NO_CABLE:
				// no cable: nothing to wait for, so no blinking. Dim, so the colour still shows the source.
				blinkBrightness = 0.3f;
				break;
			case TRIG_STATUS_HOLDOFF:
				// holdoff timeout
				blinkBrightness = 0.4f + 0.6f * std::pow((std::sin(blinkPhase * 2.0f * float(M_PI)) + 1.0f) / 2.0f, 2.0f);
				break;
			case TRIG_STATUS_SCANNING:
			case TRIG_STATUS_ROLLING:
			case TRIG_STATUS_PRE_FILL:
				// scanning for trigger
				if (int(blinkPhase * 6.0f) % 2 == 0) blinkBrightness = 0.1f;
				break;
			default:// capturing or frozen: on
				break;
		}

		// The CV lights: white when the channel draws for CV, dark for audio. Right after a cable was plugged in
		// and CV or audio was to be picked from its source, the light blinks fast for a moment instead: green
		// when it was picked, red when the source didn't tell (see cvAutoBlinkRequest).
		const float lightTime_s = 1001.0f * lastSampleTime;// updateLights() runs every 1001 samples, see process()
		for (int ch = 0; ch < 4; ch++) {
			const int request = cvAutoBlinkRequest[ch].exchange(CV_AUTO_NONE);
			if (request != CV_AUTO_NONE) {
				cvAutoBlink_s[ch] = CV_AUTO_BLINK_S;
				cvAutoBlinkResult[ch] = request;
			}
			const float white = float(cvMode[ch].load());
			float red = white;
			float green = white;
			float blue = white;
			if (cvAutoBlink_s[ch] > 0.0f) {
				cvAutoBlink_s[ch] -= lightTime_s;
				// on for the first half of each cycle, counted from the end of the blinking
				const bool on = std::fmod(std::max(cvAutoBlink_s[ch], 0.0f) * CV_AUTO_BLINK_HZ, 1.0f) >= 0.5f;
				red = (on && cvAutoBlinkResult[ch] == CV_AUTO_UNKNOWN) ? 1.0f : 0.0f;
				green = (on && cvAutoBlinkResult[ch] == CV_AUTO_PICKED) ? 1.0f : 0.0f;
				blue = 0.0f;
			}
			lights[CV_OR_AUDIO_LIGHT_RGB + 3 * ch + 0].setBrightness(red);
			lights[CV_OR_AUDIO_LIGHT_RGB + 3 * ch + 1].setBrightness(green);
			lights[CV_OR_AUDIO_LIGHT_RGB + 3 * ch + 2].setBrightness(blue);
		}

		bool lissajous = trigMode==TRIG_MODE_XY;

		lights[TRIG_SOURCE_LIGHT_RGB + 0].setBrightness(getRed(trigSource)*blinkBrightness);
		lights[TRIG_SOURCE_LIGHT_RGB + 1].setBrightness(getGreen(trigSource)*blinkBrightness);
		lights[TRIG_SOURCE_LIGHT_RGB + 2].setBrightness(getBlue(trigSource)*blinkBrightness);

		lights[TRIG_MODE_AUTO_LIGHT].setBrightness(trigMode==TRIG_MODE_AUTO ? 1.0f : 0.0f);
		lights[TRIG_MODE_NORM_LIGHT].setBrightness(trigMode==TRIG_MODE_NORM ? 1.0f : 0.0f);
		lights[TRIG_MODE_SOLO_LIGHT].setBrightness(trigMode==TRIG_MODE_SOLO ? 1.0f : 0.0f);
		lights[TRIG_MODE_XY_LIGHT].setBrightness(lissajous ? 1.0f : 0.0f);

		lights[TRIG_EDGE_RISE_LIGHT].setBrightness(trigEdge == TRIG_EDGE_RISE? 1.0f : 0.0f);
		lights[TRIG_EDGE_FALL_LIGHT].setBrightness(trigEdge == TRIG_EDGE_FALL? 1.0f : 0.0f);

		lights[AUTO_TIME_LIGHT].setBrightness(autoTimeMode ? 1.0f : 0.0f);

		lights[FREEZE_LIGHT_RGB+0].setBrightness(frozen || freezePending? 1.0f : 0.0f);
		lights[FREEZE_LIGHT_RGB+1].setBrightness(freezePending ? 1.0f : 0.0f);
		//lights[FREEZE_LIGHT_RGB+2].setBrightness(frozen ? 0.0f : 0.0f);
	}
};

std::string TriggerStatusLightInfo::getDescription() {
	const Scope* scope = dynamic_cast<Scope*>(module);
	if (!scope) return LightInfo::getDescription();
	const int source = scope->trigSource.load(std::memory_order_relaxed);
	const std::string name = source < TRIG_SOURCE_EXT ? std::string(1, char('A' + source)) : "Ext";
	switch (scope->triggerStatus.load(std::memory_order_relaxed)) {
		case TRIG_STATUS_NO_CABLE:  return name + ": no signal";
		case TRIG_STATUS_CAPTURING: return name + ": capturing";
		case TRIG_STATUS_FROZEN:    return "Frozen";
		case TRIG_STATUS_PRE_FILL:  return name + ": filling pre-trigger";
		case TRIG_STATUS_ROLLING:   return name + ": scanning for a trigger, rolling signal";
		case TRIG_STATUS_HOLDOFF: {
			const float left = std::max(scope->holdoffTime_s.load(std::memory_order_relaxed), 0.0f);
			return left < 1.0f ? string::f("%s: holdoff, %.0f ms left", name.c_str(), left * 1000.0f)
			                   : string::f("%s: holdoff, %.1f s left", name.c_str(), left);
		}
		case TRIG_STATUS_SCANNING:  return name + ": scanning for a trigger";
		default:                    return name;
	}
}

float TimeDivQuantity::getDisplayValue() {
	const float knob = ParamQuantity::getDisplayValue();
	const Scope* scope = dynamic_cast<Scope*>(module);
	if (!scope) return knob;
	return std::min(knob, scope->maxTimeDiv());
}

std::string TimeDivQuantity::getDescription() {
	const Scope* scope = dynamic_cast<Scope*>(module);
	if (scope && ParamQuantity::getDisplayValue() > scope->maxTimeDiv()) {
		const GridLayout& layout = scope->gridLayout();
		const float sampleRate = scope->sampleRate.load(std::memory_order_relaxed);
		return string::f("Capped: at %g kHz the buffer holds %.3g s, which is %.2g s/div on the %.0f x %.0f grid",
			sampleRate / 1000.0f, float(BUFFER_SIZE - BUFFER_GUARD) / sampleRate, scope->maxTimeDiv(), layout.divsVert, layout.divsHoriz);
	}
	return ParamQuantity::getDescription();
}













static std::string fontPath;

struct ScopeDisplay : OpaqueWidget {
	Scope* module{};
	bool showPolyMenu = false;
	int frame = 0;

	float lastTrigLevel = -999.0f;
	float trigVisibilityTimer = 0.0f;


	const float column0 = 0.0f;
	const float column1 = 0.975f*1.0f/6.0f;
	const float column2 = 0.975f*2.0f/6.0f;
	const float column3 = 0.975f*2.8f/6.0f;
	const float column4 = 0.975f*4.4f/6.0f;
	const float column5 = 0.975f*5.0f/6.0f;

	ScopeDisplay() = default;

	void step() override {
		// The buffers are allocated and freed on the UI thread, see Scope::buffer. Rack steps every widget each
		// frame, also off screen. (MetaModule steps it only while the Scope is on screen.)
		if (module) module->manageBuffers();
		OpaqueWidget::step();
	}

	static void drawText(const DrawArgs& args, const std::vector<std::string>& text, const float fontSize, const float y, const std::vector<float>& x, const NVGcolor color) {
		if (text[0].empty()) return;

		nvgBeginPath(args.vg);
		nvgFillColor(args.vg, color);

		for (int i = 0; i < text.size() ; i++) {
			nvgText(args.vg, x[i], y, text[i].c_str(), nullptr);
		}
	}

	static void setupFont(const DrawArgs& args, const float fontSize) {
		if (fontPath.empty()) {
			fontPath = asset::system("res/fonts/ShareTechMono-Regular.ttf");
			//fontPath = asset::plugin(pluginInstance, "res/fonts/FragmentMono-Regular.ttf");
		}
		if (!fontPath.empty()) {
			std::shared_ptr<Font> font = APP->window->loadFont(fontPath);

			if (font) {
				nvgFontFaceId(args.vg, font->handle);
			}
		}
		nvgFontSize(args.vg, fontSize);
		nvgTextAlign(args.vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE );
		nvgTextLetterSpacing(args.vg, 0.0f);
		nvgFontBlur(args.vg, 0.0f);
	}

	static NVGcolor getColor(const int ch) {
		switch (ch) {
		case 0: return color0;
		case 1: return color1;
		case 2: return color2;
		case 3: return color3;
		default: return colorExt;
		}
	}

	void drawStaticWaveform(const DrawArgs& args) const {

		// Center line
		nvgBeginPath(args.vg);
		nvgStrokeColor(args.vg, colorBaseline);
		nvgStrokeWidth(args.vg, 1.0f);
		nvgMoveTo(args.vg, 0, box.size.y * 0.5f);
		nvgLineTo(args.vg, box.size.x, box.size.y * 0.5f);
		nvgStroke(args.vg);

		// Damped sine
		nvgBeginPath(args.vg);
		nvgStrokeColor(args.vg, color2);
		nvgStrokeWidth(args.vg, 2.0f); // Bold line
		nvgLineJoin(args.vg, NVG_ROUND);

		const float cy = box.size.y * 0.5f;
		const float w = box.size.x;
		const float amp = box.size.y * 0.4f;

		for (float x = 0; x <= w; x += 3.0f) {
			// normalize x
			float t = (x / w - 0.5f) * 2.0f;

			// High freq sin * gaussian
			float y = std::sin(t * 20.0f) * std::exp(-5.0f * t * t);

			float py = cy - (y * amp);

			if (x == 0) nvgMoveTo(args.vg, x, py);
			else nvgLineTo(args.vg, x, py);
		}
		nvgStroke(args.vg);
	}

	void onButton(const ButtonEvent& e) override {
		if (e.action == GLFW_PRESS) {
			if (showPolyMenu) {
				const float height = box.size.y;
				const float width = box.size.x;
				const float colW = width / 4.0f;

				const float headerH = height * 0.18f;
				const float gridY = height * 0.35f;
				const float gridH = height * 0.38f;
				const float xyY = gridY + gridH + (height * 0.05f);
				const float btnH = height * 0.08f;
				const float btnW = colW * 0.25f;
				const float space = colW * 0.04f;

				if (e.button == GLFW_MOUSE_BUTTON_LEFT && e.pos.y < headerH) {
					const int ch = clamp((int)(e.pos.x / colW), 0, 3);
					float channelX = float(ch) * colW;

					float acW = colW * 0.22f;
					float acH = headerH * 0.45f;
					float acX = channelX + colW - acW - (colW * 0.05f);
					float acY = headerH * 0.25f;

					if (e.pos.x >= acX && e.pos.x <= acX + acW &&
						e.pos.y >= acY && e.pos.y <= acY + acH) {
						module->acCoupled[ch].store(!module->acCoupled[ch].load());
						e.consume(this);
						return;
					}
				}

				// Right-click or header-click to close menu
				if (e.button == GLFW_MOUSE_BUTTON_RIGHT || (e.button == GLFW_MOUSE_BUTTON_LEFT && e.pos.y < headerH)) {
					showPolyMenu = false;
					e.consume(this);
					return;
				}

				if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
					const int ch = clamp((int)(e.pos.x / colW), 0, 3);
					float channelX = float(ch) * colW;

					int activePoly = module->polyCount[ch].load();
					if (activePoly <= 0) {
						e.consume(this); // Channel unpatched, ignore click
						return;
					}


					float center = channelX + colW * 0.5f;

					// Trigger Selection Row
					if (e.pos.y >= headerH && e.pos.y < gridY) {
						int currentTrig = module->polyTrig[ch].load();
						if (e.pos.x < center) {
							currentTrig--; // Left half clicked: decrement
							if (currentTrig < 0) currentTrig = activePoly - 1;
						} else {
							currentTrig++; // Right half clicked: increment
							if (currentTrig >= activePoly) currentTrig = 0;
						}
						module->polyTrig[ch].store(currentTrig);
						e.consume(this);
						return;
					}

					// 4x4 Grid
					float gridWidth = colW * 0.75f;
					float offsetX = channelX + (colW - gridWidth) * 0.5f;

					if (e.pos.y >= gridY && e.pos.y <= gridY + gridH &&
						e.pos.x >= offsetX && e.pos.x <= offsetX + gridWidth) {

						float cellW = gridWidth / 4.0f;
						float cellH = gridH / 4.0f;

						int col = int((e.pos.x - offsetX) / cellW);
						int row = int((e.pos.y - gridY) / cellH);
						int bit = row * 4 + col;

						if (bit >= 0 && bit < activePoly) {
							uint16_t mask = module->polyViewMask[ch].load();
							mask ^= (1 << bit);
							module->polyViewMask[ch].store(mask);
						}
						e.consume(this);
						return;
					}

					// XY Routing Buttons
					float p1y = xyY;
					float p2y = xyY + btnH + 4.0f;

					if (e.pos.y >= p1y && e.pos.y <= p2y + btnH) {
						int plotIdx = (e.pos.y < p2y) ? 0 : 1;
						float yTarget = (plotIdx == 0) ? p1y : p2y;

						if (e.pos.y >= yTarget && e.pos.y <= yTarget + btnH) {
							float xLeft = center - btnW - space;
							float xRight = center + space;

							int axis = -1;
							if (e.pos.x >= xLeft && e.pos.x <= xLeft + btnW) axis = 0;
							else if (e.pos.x >= xRight && e.pos.x <= xRight + btnW) axis = 1;

							if (axis != -1) {
								if (axis == 0) {
									module->xySourceX[plotIdx] = (module->xySourceX[plotIdx] == ch) ? 4 : ch;
								} else {
									module->xySourceY[plotIdx] = (module->xySourceY[plotIdx] == ch) ? 4 : ch;
								}
							}
						}
						e.consume(this);
						return;
					}

					e.consume(this);
					return;
				}
			} else if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
				showPolyMenu = true;
				e.consume(this);
				return;
			}
		}

		OpaqueWidget::onButton(e);
	}

	void drawPolyMenu(const DrawArgs& args) const {
		if (!module) return;

		const float width = box.size.x;
		const float height = box.size.y;
		const float colW = width / 4.0f;

		const float headerH = height * 0.18f;
		const float trigY = headerH + (height * 0.08f);
		const float gridY = height * 0.35f;
		const float gridH = height * 0.38f;
		const float xyY = gridY + gridH + (height * 0.05f);
		const float btnH = height * 0.08f;
		const float btnW = colW * 0.25f;
		const float space = colW * 0.04f;

		// Dim background
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 0, 0, width, height);
		nvgFillColor(args.vg, colorMenuBackground);
		nvgFill(args.vg);

		// Separators
		nvgBeginPath(args.vg);
		nvgStrokeWidth(args.vg, 1.0f);
		nvgStrokeColor(args.vg, colorMenuSeparators);
		for (int i = 1; i < 4; i++) {
			nvgMoveTo(args.vg, i * colW, 0);
			nvgLineTo(args.vg, i * colW, height);
		}
		nvgMoveTo(args.vg, 0, headerH);
		nvgLineTo(args.vg, width, headerH);
		nvgStroke(args.vg);

		setupFont(args, 11.0f);
		nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

		for (int channel = 0; channel < 4; channel++) {
			const float channel_x = channel * colW;
			const float center = channel_x + colW * 0.5f;

			const int activePoly = module->polyCount[channel].load();
			const int trigCh = module->polyTrig[channel].load();
			const uint16_t viewMask = module->polyViewMask[channel].load();
			const bool patched = activePoly > 0;

			NVGcolor themeColor = getColor(channel);
			NVGcolor themeColorUnpatched = getColor(channel);
			themeColorUnpatched.a = colorMenuUnpatchedThemeAlpha;

			// Header Row
			nvgFontSize(args.vg, 11.0f);
			nvgFillColor(args.vg, patched ? themeColor : themeColorUnpatched);
			char headerText[8];
			snprintf(headerText, sizeof(headerText), "CH %c", 'A' + channel);
			nvgText(args.vg, center, headerH * 0.45f, headerText, nullptr);

			// AC coupling
			float acW = colW * 0.22f;
			float acH = headerH * 0.45f;
			float acX = channel_x + colW - acW - (colW * 0.05f);
			float acY = headerH * 0.25f;
			bool isAC = module->acCoupled[channel].load();

			nvgBeginPath(args.vg);
			nvgRoundedRect(args.vg, acX, acY, acW, acH, 2.0f);
			nvgFillColor(args.vg, isAC ? themeColor : colorMenuGrayDark);
			nvgFill(args.vg);

			nvgFontSize(args.vg, 9.0f);
			nvgFillColor(args.vg, isAC ? colorMenuInactiveText : colorMenuActiveText);
			nvgText(args.vg, acX + acW * 0.5f, acY + acH * 0.5f + 1.0f, isAC ? "AC" : "DC", nullptr);

			// Trigger Row
			nvgFontSize(args.vg, 9.0f);
			if (!patched) {
				nvgFillColor(args.vg, colorMenuUnpatched);
				nvgText(args.vg, center, trigY, "TRIG: ---", nullptr);
			} else {
				nvgFillColor(args.vg, colorMenuActiveText);
				char trigText[32];
				if (activePoly == 1) snprintf(trigText, sizeof(trigText), "TRIG: - 1 -");
				else snprintf(trigText, sizeof(trigText), "TRIG: < %d >", trigCh + 1);
				nvgText(args.vg, center, trigY, trigText, nullptr);
			}

			// 4x4 Grid
			drawPolyMenuGrid(args.vg, channel_x, colW, gridY, gridH, activePoly, viewMask, patched);

			// XY Routing Buttons
			nvgFontSize(args.vg, 8.0f);
			nvgFillColor(args.vg, patched ? colorMenuPatchedText : colorMenuUnpatchedText);
			nvgText(args.vg, center, xyY - (height * 0.02f), "XY ROUTING", nullptr);

			float p1y = xyY;
			float p2y = xyY + btnH + 4.0f;

			auto drawXYBtn = [&](float y, int plotIdx, int axis, const char* label, NVGcolor activeColor) {
				float x = center + (axis == 0 ? -btnW - space : space);
				bool isActive = patched && ((axis == 0) ? (module->xySourceX[plotIdx] == channel) : (module->xySourceY[plotIdx] == channel));

				nvgBeginPath(args.vg);
				nvgRoundedRect(args.vg, x, y, btnW, btnH, 2.0f);
				nvgFillColor(args.vg, isActive ? activeColor : colorMenuGrayDark);
				nvgFill(args.vg);

				if (!patched) {
					nvgFillColor(args.vg, colorMenuUnpatchedText);
				} else {
					nvgFillColor(args.vg, isActive ? colorMenuInactiveText : colorMenuActiveText);
				}
				nvgText(args.vg, x + btnW * 0.5f, y + btnH * 0.5f + 1.0f, label, nullptr);
			};

			drawXYBtn(p1y, 0, 0, "X1", colorXY1);
			drawXYBtn(p1y, 0, 1, "Y1", colorXY1);
			drawXYBtn(p2y, 1, 0, "X2", colorXY2);
			drawXYBtn(p2y, 1, 1, "Y2", colorXY2);
		}
	}

	static void drawPolyMenuGrid(NVGcontext* vg, float channel_x, float colWidth, float gridY, float gridHeight, int activePoly, uint16_t viewMask, bool active) {
		const float gridWidth = colWidth * 0.75f;
		const float cellW = gridWidth / 4.0f;
		const float cellH = gridHeight / 4.0f;
		const float offsetX = channel_x + (colWidth - gridWidth) * 0.5f;

		// grid lines
		nvgBeginPath(vg);
		nvgStrokeWidth(vg, 0.5f);
		nvgStrokeColor(vg, colorMenuGridStroke);
		for (int i = 0; i <= 4; i++) {
			nvgMoveTo(vg, offsetX, gridY + i * cellH);
			nvgLineTo(vg, offsetX + gridWidth, gridY + i * cellH);
			nvgMoveTo(vg, offsetX + i * cellW, gridY);
			nvgLineTo(vg, offsetX + i * cellW, gridY + gridHeight);
		}
		nvgStroke(vg);

		// numbers & highlight boxes
		nvgFontSize(vg, 10.0f);
		nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

		for (int i = 0; i < 16; i++) {
			const int row = i / 4;
			const int col = i % 4;
			const float x = offsetX + col * cellW;
			const float y = gridY + row * cellH;

			const bool exists = (i < activePoly);
			const bool viewed = (viewMask & (1 << i));

			if (exists && viewed) {
				nvgBeginPath(vg);
				nvgRect(vg, x, y, cellW, cellH);
				nvgFillColor(vg, colorMenuGrayDark);
				nvgFill(vg);
			}

			NVGcolor textColor;
			if (!active || !exists) {
				textColor = colorMenuUnpatchedText;
			} else if (viewed) {
				textColor = colorMenuActiveText;
			} else {
				textColor = colorMenuActiveHiddenText;
			}

			nvgFillColor(vg, textColor);
			char num[4];
			snprintf(num, sizeof(num), "%d", i + 1);
			nvgText(vg, x + cellW * 0.5f, y + cellH * 0.5f + 1.0f, num, nullptr);
		}
	}

	void drawWaveforms(const DrawArgs& args, int ch) const {
		if (!module) return;
		if (!module->inputs[Scope::A_INPUT + ch].isConnected()) return;

		int trigP = module->polyTrig[ch].load();
		uint16_t viewMask = module->polyViewMask[ch].load();
		int activePoly = module->polyCount[ch].load();

		// poly traces
		NVGcolor color = getColor(ch);
		NVGcolor ghostColor = getColor(ch);
		ghostColor.a = 0.3f;

		float scanline_x = -100.0f;

		for (int p = 0; p < activePoly; p++) {
			if (p != trigP && (viewMask & (1 << p))) {
				if (module->displayBuffer(ch, p) == nullptr) continue;
				float sx = drawWaveform(args, ch, ghostColor, STROKE_WAVE_POLY, p, PX_WAVE_POLY);
				if (sx > scanline_x) scanline_x = sx;
			}
		}

		if (viewMask & (1 << trigP)) {
			if (module->displayBuffer(ch, trigP) != nullptr) {
				float sx = drawWaveform(args, ch, color, STROKE_WAVE, trigP, PX_WAVE);
				if (sx > scanline_x) scanline_x = sx;
			}
		}

		if (module->showScanline && scanline_x > -1.0f) {
			// scanline
			nvgBeginPath(args.vg);
			nvgStrokeColor(args.vg, colorScanLine); // Faint white
			nvgStrokeWidth(args.vg, STROKE_SCANLINE);
			nvgMoveTo(args.vg, scanline_x, 0);
			nvgLineTo(args.vg, scanline_x, box.size.y);
			nvgStroke(args.vg);
		}
	}

	float drawWaveform(const DrawArgs& args, int ch, NVGcolor color, float strokeWidth, int poly, float px_step) const {
		float scale = module->scale[ch];
		if (scale < -0.5f) return -100.0f;
		const ScopeBuffer* sb = module->displayBuffer(ch, poly);
		if (sb == nullptr) return -100.0f;
		const float* buf = sb->samples;
		float offset = module->offset[ch];
		float timePerDiv_s = module->getTimeDiv();

		const float width_px = box.size.x/px_step;
		const float totalTime_s = module->gridLayout().divsHoriz * timePerDiv_s;
		const float samplesToDraw = totalTime_s * module->sampleRate;

		if (samplesToDraw < 2.0f) return -100.0f;

		// Snapshot of the positions for this whole frame, as running counts (see Scope::writeCount),
		// so each sample can be checked with Scope::sampleInBuffer().
		// The audio thread keeps writing while we draw. Reading writeCount only once means the whole frame
		// agrees on where the write head is. The ring indices are derived from the counts for the same reason:
		// reading triggerIndex and triggerCount separately could catch a trigger in between.
		const uint32_t countWrite = module->writeCount.load();
		const uint32_t countTrigger = module->triggerCount.load();
		const uint32_t countLastTrig = module->lastTriggerCount.load();
		const bool filled = module->bufferFilled.load();
		int sSinceTrig = module->samplesSinceTrigger.load();
		bool idxValid = module->triggerValid.load();
		bool idxLastValid = module->prev_triggerValid.load();
		bool recording = module->recording.load();
		//float hz = module->autoTimeFrequency_hz.load();
		bool frozen = module->frozen.load();
		int trigMode = module->trigMode.load();


		double samplesPerPixel = samplesToDraw / width_px;

		// We calculate the number of samples in a single cycle of 20kHz (limit of human hearing).
		// If a pixel covers less time than this, we draw smooth vector lines (preserves shape).
		// If a pixel covers more time, we switch to min/max bars.
		float aliasingThreshold = 0.5f * module->sampleRate / 20000.0f;

		// CV mode draws a line instead of bars, but it must not drop samples either: picking one sample per
		// pixel (as the zoomed in drawing does) missed short pulses, which fell between the picked samples.
		// So from more than one sample per pixel it goes through the same per pixel min/max as the bars, see
		// the zoomed out branch.
		const bool cv = module->cvMode[ch];
		bool zoomedOut = cv ? samplesPerPixel > 1.0 : samplesPerPixel > aliasingThreshold;

		nvgBeginPath(args.vg);
		nvgStrokeColor(args.vg, color);


		bool isRolling = !idxValid && !frozen && trigMode == TRIG_MODE_AUTO;
		// If we are waiting for a trigger in NORM/SOLO mode, keep the screen completely blank
		if (!idxValid && !isRolling && !frozen) {
			// blank in NORM and SINGLE until trigger found
			return -100.0f;
		}

		// Pre-trigger (see TRIG_POS_LEFT): a capture is drawn from 'pre' samples before its trigger, so the
		// trigger sits that far into the screen. Both captures use the current time/div, like the rest of the
		// drawing. While recording, those first pre samples were all there when the sweep started.
		// Not for a fake trigger (see Scope::lastTriggerFake): that is where the rolled view starts, so it is
		// drawn from there. The current trigger is fake when it is not valid (frozen rolled view).
		const int64_t pre = module->preTriggerSamples(timePerDiv_s);
		const int64_t preNew = idxValid ? pre : 0;
		const int64_t preOld = module->lastTriggerFake.load() ? 0 : pre;
		// Where the new data starts (left part of the screen): preNew samples before the trigger, or the start
		// of the rolled view. The old data (right of the scanline) starts preOld samples before the previous trigger.
		int idxAnchor = int((countTrigger - uint32_t(preNew)) & BUFFER_MASK);
		uint32_t countAnchor = countTrigger - uint32_t(preNew);
		const uint32_t countOldAnchor = countLastTrig - uint32_t(preOld);
		const int idxOldAnchor = int(countOldAnchor & BUFFER_MASK);
		// How much of the new data there is while recording, counted from its start.
		const int64_t newRecorded = preNew + int64_t(sSinceTrig);
		// How many samples each part's first sample is right of where its trigger really was (see
		// Scope::triggerShift). The trace is drawn that much to the right. 0 when rolling.
		// A capture starts at a whole sample, pre samples before its trigger, but the trigger belongs exactly
		// preTriggerExact() in: the trace moves left by the difference (0 to under 1 sample).
		const double preRest = double(pre) - module->preTriggerExact(timePerDiv_s);
		const double shiftNew = isRolling ? 0.0 : double(module->triggerShift.load()) - (preNew > 0 ? preRest : 0.0);
		const double shiftOld = double(module->lastTriggerShift.load()) - (preOld > 0 ? preRest : 0.0);

		int drawLimit_px = int(width_px)+1;
		const bool holdoffActive = module->holdoffTime_s > 0.0f;
		int64_t minOffsetNew = 0;// the new data's first sample offset that may be drawn (see the rolling part below)

		// Snapshot the exact amount of safe data we can draw this frame
		int rollingLookback = (int)samplesToDraw;
		if (rollingLookback > BUFFER_SIZE - BUFFER_GUARD) rollingLookback = BUFFER_SIZE - BUFFER_GUARD;

		// How many samples each part of the screen may show, counted from its start.
		// New data: while recording, only what is recorded so far; when rolling, one screen; otherwise
		// one screen, as far as it is written.
		// Old data (the previous capture, right of the scanline): one screen, but not past the new trigger.
		// A capture is recorded for the time/div of its sweep. When time/div went up after that (Auto time
		// does that between sweeps), the capture alone no longer fills the screen: then the samples that
		// followed it fill the rest, as far as they are written. The previous capture stops at the new trigger,
		// as what comes after that is the new sweep, already drawn left of the scanline: drawing it right of
		// the scanline too would show the same samples twice.
		// With time/div unchanged, that is exactly the capture (samplesToRecord in triggerResponse()).
		// The counts are subtracted as uint32 (see Scope::writeCount), so this also works when they wrapped.
		// Lengths count from each part's start (countAnchor / countOldAnchor), which includes the pre-trigger part.
		// Plus the samples a capture has beyond the screen, so the trace reaches the right edge (see
		// Scope::SCREEN_EXTRA_SAMPLES).
		const int64_t screenSamples = int64_t(samplesToDraw) + Scope::SCREEN_EXTRA_SAMPLES;
		const int64_t lengthNew = recording ? newRecorded
		                        : isRolling ? int64_t(rollingLookback)
		                        : std::min(int64_t(uint32_t(countWrite - countAnchor)), screenSamples);
		const int64_t lengthOld = std::min(int64_t(uint32_t(countAnchor - countOldAnchor)), screenSamples);

		if (recording) { //  || holdoffActive is not needed, as all data is new when holdoff is active
			// we only draw enough pixels to reach writeIndex from the start (the pre-trigger part is there at once)
			double validPixels = (double)newRecorded / samplesPerPixel;
			drawLimit_px = (int)validPixels;

			if (drawLimit_px > int(width_px)+1) drawLimit_px = int(width_px)+1;
			if (drawLimit_px < 0) drawLimit_px = 0;
		} else if (isRolling) {
			// Calculate where the screen starts relative to the write head:
			// the newest sample ends at the right edge, so the screen starts one screen-length back.
			// rollingLookback is capped to BUFFER_SIZE - BUFFER_GUARD, all the display may use.
			// Scope::maxTimeDiv() keeps a screen within that, so the view always fills the width.
			countAnchor = countWrite - uint32_t(rollingLookback);
			idxAnchor = int(countAnchor & BUFFER_MASK);
			// Right after an unfreeze, only the samples since (see Scope::freshCount): the left part stays empty
			// until they fill the view.
			minOffsetNew = std::max(int64_t(0), int64_t(rollingLookback) - int64_t(module->freshSamples(countWrite)));
		}

		// (There used to be a decimation step here, reading only every n-th sample of a pixel when it covered
		// many, and a cached samples per pixel to keep that step from changing during a sweep. Every sample
		// is counted now, through the block summaries, see Scope::scanMinMax(), so neither is needed.)

		bool first = true;

		if (zoomedOut) {
			nvgLineCap(args.vg, LINECAP_WAVE_ZOOM_OUT);
			nvgLineJoin(args.vg, LINEJOIN_WAVE_ZOOM_OUT);
			nvgStrokeWidth(args.vg, strokeWidth);
			bool wasNewData = true;
			// Pixels whose samples are all overwritten (or not written yet) are skipped, see sampleInBuffer().
			// After such a gap the next drawn pixel must start a new line (nvgMoveTo), else nanovg would
			// draw a straight line across the gap.
			bool gap = false;
			for (int curr_px = int(WAVE_START_PX); curr_px <= int(width_px)+1; curr_px += 1) {
				// left: new
				// right: old
				// extreme right: ahead of bufferhead
				bool isNewData = true;
				if (recording) {
					isNewData = curr_px <= drawLimit_px;
				}

				// If we drawing past writeIndex, then we draw old data from previous trigger.
				// else we draw from current trigger.
				const uint32_t startCount = isNewData ? countAnchor : countOldAnchor;// the count of this part's first sample

				if (!isNewData && !idxLastValid) {
					// We are asked to draw history, but we have no history yet.
					// Stop drawing.
					break;
				}

				int sampleOffset = (int)(curr_px * samplesPerPixel);

				// Thread-safe bounds check based on our snapshot
				if (!recording && trigMode == TRIG_MODE_AUTO) {
					if (sampleOffset >= rollingLookback) break;
				} else if (sampleOffset >= BUFFER_SIZE) {
					break;
				}
				// Past what this part may show (see lengthNew / lengthOld): nothing more to draw here. (The new data while
				// recording is limited per sample below, as its last pixel is only partly recorded.)
				const int64_t lengthHere = isNewData ? lengthNew : lengthOld;
				if (sampleOffset >= lengthHere && !(isNewData && recording)) break;
				// Samples already overwritten by newer data, or not written yet, are skipped one by one in the
				// loop below (sampleInBuffer). So when the write head has started overwriting a capture from
				// its start, the part of it that is left still shows: the trace wears away from the left
				// instead of disappearing all at once.

				const int iterStart = (int)(curr_px * samplesPerPixel);
				int iterEnd = (int)((curr_px + 1) * samplesPerPixel);
				if (iterEnd <= iterStart) iterEnd = iterStart + 1;

				/*
				if (!recording && trigMode == TRIG_MODE_AUTO) {
					// rolling in AUTO
					int readIdx = (startIdx + iterEnd) & BUFFER_MASK;

					// Calculate distance from Read Head to Write Head
					int distToHead = (idxWrite - readIdx) & BUFFER_MASK;

					// If the distance is huge
					// it means readIdx is actually ahead of writeIndex.
					// If the distance is tiny, we are catching up to the head.

					// If we are too close to the write head from the wrong side
					// stop drawing.
					if (distToHead > BUFFER_SIZE - (int)(samplesPerPixel + 4000)) {
						break;
					}
				}
				*/

				// The lowest and highest sample of this pixel, all of its samples counted (see Scope::scanMinMax()),
				// but not past what this part may show (while recording: we bumped into old data).
				// iterStart can be negative (the pixel left of the screen edge): the counts then wrap, which still
				// gives the right samples.
				// Not before minOffsetNew either (rolling right after an unfreeze).
				MinMax mm;
				const int64_t scanFrom = isNewData ? std::max(int64_t(iterStart), minOffsetNew) : int64_t(iterStart);
				Scope::scanMinMax(*sb, startCount, int(scanFrom), int(std::min(int64_t(iterEnd), lengthHere)), countWrite, filled, mm);
				const bool found = mm.found;
				const float minV = mm.minV;
				const float maxV = mm.maxV;
				const int minOffset = mm.minOffset;// where minV and maxV are (first time), for CV mode
				const int maxOffset = mm.maxOffset;

				if (found && cv) {
					// CV: a line through this pixel's lowest and highest sample, each drawn where it really is
					// (see shiftNew) and in the order they came. A slow ramp then stays a clean line, a step stays
					// a step, and a pulse shorter than a pixel still shows as a spike.
					const double shift = isNewData ? shiftNew : shiftOld;
					const bool minFirst = minOffset <= maxOffset;
					const int offset1 = minFirst ? minOffset : maxOffset;
					const int offset2 = minFirst ? maxOffset : minOffset;
					const float y1 = clamp(volt2PxVert(minFirst ? minV : maxV, offset, scale), -10000.0f, box.size.y+10000.0f);
					const float y2 = clamp(volt2PxVert(minFirst ? maxV : minV, offset, scale), -10000.0f, box.size.y+10000.0f);
					const float px1 = float((double(offset1) + shift) / samplesPerPixel)*px_step+WAVE_PX_OFFSET;
					const float px2 = float((double(offset2) + shift) / samplesPerPixel)*px_step+WAVE_PX_OFFSET;
					if (first || gap || (wasNewData && !isNewData)) {
						nvgMoveTo(args.vg, px1, y1);
						first = false;
						gap = false;
					} else {
						nvgLineTo(args.vg, px1, y1);
					}
					if (offset2 != offset1) nvgLineTo(args.vg, px2, y2);
				} else if (found) {
					float yTop = volt2PxVert(maxV, offset, scale);
					float yBottom = volt2PxVert(minV, offset, scale);

					yTop = clamp(yTop, -10000.0f, box.size.y+10000.0f);
					yBottom = clamp(yBottom, -10000.0f, box.size.y+10000.0f);

					// A bar sits where its samples really are: moved right by the trigger's shift (see shiftNew).
					// Less than a pixel at this zoom, but it keeps the trace still from sweep to sweep.
					const double shiftPx = (isNewData ? shiftNew : shiftOld) / samplesPerPixel;
					auto px = float(double(curr_px) + shiftPx)*px_step+WAVE_PX_OFFSET;
					// Each pixel is a vertical bar from min to max, and one line zig-zags through all bars.
					// Which end a bar starts at is decided by the pixel position alone: even pixels top to
					// bottom, odd pixels bottom to top. So consecutive bars are joined bottom-to-bottom, then
					// top-to-top, and so on.
					// Why not start each bar at the end closest to where the line is: then every bar depends
					// on all bars before it, back to where the line started. The old data right of the scanline
					// starts at a pixel that moves every frame, so its bars could flip from frame to frame, and
					// the trace there shimmered. With bars only half a pixel apart, the joins look the same.
					const bool topFirst = (curr_px & 1) == 0;
					const float yStart = topFirst ? yTop : yBottom;
					const float yEnd = topFirst ? yBottom : yTop;
					if (first || gap || (wasNewData && !isNewData)) {
						nvgMoveTo(args.vg, px, yStart);
						first = false;
						gap = false;
					} else {
						nvgLineTo(args.vg, px, yStart);
					}
					nvgLineTo(args.vg, px, yEnd);
				} else {
					// no usable sample in this pixel: the next drawn one starts a new line
					gap = true;
				}
				wasNewData = isNewData;
			}
		} else {
			// zoomed in
			nvgStrokeWidth(args.vg, strokeWidth);
			nvgLineCap(args.vg, LINECAP_WAVE_ZOOM_IN);
			nvgLineJoin(args.vg, LINEJOIN_WAVE_ZOOM_IN);

			float stepWidth = 1.0f;
			if (samplesPerPixel < 1.0f) {
				// If 1 sample is 10 pixels wide, we step 10 pixels at a time
				stepWidth = 1.0f / (float)samplesPerPixel;
			}

			bool wasNewData = true;
			// Points whose sample is overwritten (or not written yet) are skipped, see sampleInBuffer().
			// After such a gap the next drawn point must start a new line (nvgMoveTo).
			bool gap = false;

			// One step past the right edge, and one more: the trace may sit up to a sample left of the sample grid
			// (see Scope::preTriggerSamples()), and the line must still reach the edge.
			for (float curr_px = WAVE_START_PX*stepWidth; curr_px <= width_px + 2.0f*stepWidth; curr_px += stepWidth) {

				// Which sample this point shows, counted from the start of its part of the screen. A part's samples
				// sit 'shift' samples right of the sample grid (see shiftNew), so sample k is drawn at k + shift.
				// Under 1 sample per pixel the loop steps from sample to sample (curr_px * samplesPerPixel is a
				// whole number), and only the position moves. From 1 sample per pixel it picks, per pixel, the
				// sample nearest to it.
				const double pos = double(curr_px) * samplesPerPixel;// in samples from the left edge
				const bool perSample = samplesPerPixel < 1.0;
				int sampleOffset = (int)std::round(perSample ? pos : pos - shiftNew);
				// Thread-safe bounds check based on our snapshot
				if (!recording && trigMode == TRIG_MODE_AUTO) {
					if (sampleOffset >= rollingLookback) break;
				} else if (sampleOffset >= BUFFER_SIZE) {
					break;
				}

				// This eliminates scanline jitter.
				// left: new
				// right: old
				// extreme right: ahead of bufferhead
				bool isNewData = true;
				if (recording) {
					if (sampleOffset >= newRecorded) {
						isNewData = false;
						// the nearest sample of the old data, which has its own shift
						if (!perSample) sampleOffset = (int)std::round(pos - shiftOld);
					}
				}

				// If we drawing past writeIndex, then we draw old data from previous trigger.
				// else we draw from current trigger.
				const int startIdx = isNewData ? idxAnchor : idxOldAnchor;
				const uint32_t startCount = isNewData ? countAnchor : countOldAnchor;

				if (!isNewData && !idxLastValid) {
					// We are asked to draw history, but we have no history yet.
					// Stop drawing.
					break;
				}

				// Past what this part may show (see lengthNew / lengthOld): nothing more to draw.
				// Points only move right, and new data is always left of old data, so we can stop.
				if (sampleOffset >= (isNewData ? lengthNew : lengthOld)) break;
				// Rolling right after an unfreeze: not before the fresh samples (see minOffsetNew).
				if (isNewData && sampleOffset < minOffsetNew) {
					gap = true;
					wasNewData = isNewData;
					continue;
				}

				int readIndex = (startIdx + sampleOffset) & BUFFER_MASK;

				// Skip samples already overwritten by newer data, or not written yet, so what is left
				// of a capture still shows (it wears away from the left, see the zoomed out branch).
				if (!Scope::sampleInBuffer(startCount + uint32_t(sampleOffset), countWrite, filled)) {
					gap = true;
					wasNewData = isNewData;
					continue;
				}

				/*
				if (!recording && trigMode == TRIG_MODE_AUTO) {
					// rolling in AUTO

					// Calculate distance from Read Head to Write Head
					int distToHead = (idxWrite - readIndex) & BUFFER_MASK;

					// If the distance is huge
					// it means readIdx is actually ahead of writeIndex.
					// If the distance is tiny, we are catching up to the head.

					// If we are too close to the write head from the wrong side
					// stop drawing.
					if (distToHead > BUFFER_SIZE - 4000) {
						break;
					}
				}
				*/

				const float v = buf[readIndex];
				float y = volt2PxVert(v, offset, scale);

				// clamp unseen.
				y = clamp(y, -10000.0f, box.size.y+10000.0f);

				// Where this sample really is (see sampleOffset above).
				const double shift = isNewData ? shiftNew : shiftOld;
				const float px = float((double(sampleOffset) + shift) / samplesPerPixel)*px_step+WAVE_PX_OFFSET;
				if (first || gap) {
					nvgMoveTo(args.vg, px, y);
					first = false;
					gap = false;
				} else {
					if (wasNewData && !isNewData) {
						// transition from new to old data
						nvgMoveTo(args.vg, px, y);
					} else {
						nvgLineTo(args.vg, px, y);
					}
				}
				wasNewData = isNewData;
			}
		}
		nvgStroke(args.vg);
		if (recording && float(drawLimit_px) <= width_px && !holdoffActive) {
			// scanline
			return (float)drawLimit_px*px_step+WAVE_PX_OFFSET;
		} else {
			return -100.0f;
		}
	}

	void drawAllXY(const DrawArgs& args) const {
		if (!module) return;

		for (int plot = 0; plot < 2; plot++) {
			int chX = module->xySourceX[plot];
			int chY = module->xySourceY[plot];

			if (chX >= 4 || chY >= 4) continue;

			// Connected and scaling valid?
			if (!module->inputs[Scope::A_INPUT + chX].isConnected() || module->scale[chX] < -0.5f) continue;
			if (!module->inputs[Scope::A_INPUT + chY].isConnected() || module->scale[chY] < -0.5f) continue;

			const NVGcolor color = (plot == 0) ? colorXY1 : colorXY2;

			// X is the trigger source
			const int polyX = module->polyTrig[chX].load();
			if (module->displayBuffer(chX, polyX) == nullptr) continue;

			// Y uses the context mask (4x4 Grid)
			const uint16_t maskY = module->polyViewMask[chY].load();
			const int activeY = module->polyCount[chY].load();

			// Draw Lissajous pair for every Y the user enabled in the grid
			for (int polyY = 0; polyY < activeY; polyY++) {
				if (maskY & (1 << polyY)) {
					if (module->displayBuffer(chY, polyY) == nullptr) continue;
					if (chX == chY && polyY == polyX) continue;
					drawXY(args, chX, chY, polyX, polyY, color);
				}
			}
		}
	}

	void drawXY(const DrawArgs& args, int chX, int chY, int polyX, int polyY, NVGcolor color) const {

		// Snapshot of the positions for this frame, as running counts (see Scope::writeCount and drawWaveform).
		const uint32_t countWrite = module->writeCount.load();
		const uint32_t countTrigger = module->triggerCount.load();
		const uint32_t countLastTrig = module->lastTriggerCount.load();
		const bool filled = module->bufferFilled.load();
		int idxWrite = int(countWrite & BUFFER_MASK);
		int idxTrigger = int(countTrigger & BUFFER_MASK);
		int idxLastTrig = int(countLastTrig & BUFFER_MASK);
		bool idxValid = module->triggerValid.load();
		bool idxLastValid = module->prev_triggerValid.load();

		const float* signalX = module->displayBuffer(chX, polyX)->samples; // Channel A (checked for nullptr by drawAllXY())
		const float* signalY = module->displayBuffer(chY, polyY)->samples; // Channel B

		const float timePerDiv = module->getTimeDiv();

		const float totalTime = module->gridLayout().divsHoriz * timePerDiv;// arbitrarily selected width

		int samplesToDraw = (int)(totalTime * module->sampleRate);
		if (samplesToDraw > BUFFER_SIZE - BUFFER_GUARD) samplesToDraw = BUFFER_SIZE - BUFFER_GUARD;
		if (samplesToDraw < 2) samplesToDraw = 2;

		int step = 1;
		if (samplesToDraw > XY_SAMPLE_DECIMATION) {
			step = samplesToDraw / XY_SAMPLE_DECIMATION;
			if (step < 1) step = 1;
		}

		// start index
		// X-Y draws one whole window, so a capture can only be drawn when all its samples are written
		// and none are overwritten yet: its first and last sample are both in the buffer.
		bool enoughNew = Scope::sampleInBuffer(countTrigger, countWrite, filled) && Scope::sampleInBuffer(countTrigger + uint32_t(samplesToDraw - 1), countWrite, filled);
		bool enoughOld = Scope::sampleInBuffer(countLastTrig, countWrite, filled) && Scope::sampleInBuffer(countLastTrig + uint32_t(samplesToDraw - 1), countWrite, filled);

		int startIdx;
		int endIdx;
		int countMax = samplesToDraw;
		if (idxValid && enoughNew) {
			// Draw newest data from trigger forward
			startIdx = idxTrigger;
		} else if (idxLastValid && idxValid && enoughOld) {
			// Draw old data from prev trigger till new trigger
			startIdx = idxLastTrig;
		} else {
			// Just draw latest data, ignoring triggers

			// If buffer hasn't wrapped yet, we only have 'writeIndex' amount of data.
			// Don't draw past what we have recorded. Right after an unfreeze, only the samples since (see
			// Scope::freshCount), or the line would join the old and the new.
			int available = filled ? BUFFER_SIZE - BUFFER_GUARD : idxWrite;
			available = std::min(available, int(module->freshSamples(countWrite)));

			if (countMax > available) countMax = available;

			startIdx = (idxWrite - countMax) & BUFFER_MASK;
		}

		auto drawPair = [&](const float* sigX, const float* sigY, const int scaleIdxX, const int scaleIdxY, const NVGcolor coloring) {
			bool first = true;
			nvgBeginPath(args.vg);
			nvgStrokeWidth(args.vg, STROKE_XY);
			nvgLineCap(args.vg, LINECAP_XY);
			nvgLineJoin(args.vg, LINEJOIN_XY);
			nvgStrokeColor(args.vg, coloring);
			for (int i = 0; i < countMax; i += step) {
				int idx = (startIdx + i) & BUFFER_MASK;

				// voltages to screen px
				float volX = sigX[idx];
				float volY = sigY[idx];
				float pxX = volt2PxHoriz(volX, module->offset[scaleIdxX], module->scale[scaleIdxX]);
				float pxY = volt2PxVert(volY, module->offset[scaleIdxY], module->scale[scaleIdxY]);

				if (first) {
					nvgMoveTo(args.vg, pxX, pxY);
					first = false;
				} else {
					nvgLineTo(args.vg, pxX, pxY);
				}
			}
			nvgStroke(args.vg);
		};
		drawPair(signalX, signalY, chX, chY, color);
	}

	// The module's grid, or the default one in the module browser.
	const GridLayout& gridLayout() const {
		return module ? module->gridLayout() : gridLayouts[GRID_8X20];
	}

	float volt2PxVert(float voltage, float offset_divs, float vPerDiv) const {

		const float divsVert = gridLayout().divsVert;
		const float totalVolts = divsVert * vPerDiv;

		const float pxPerVolt = box.size.y / totalVolts;
		const float centerY = box.size.y * 0.5f;

		return centerY - voltage * pxPerVolt - (box.size.y/divsVert)*offset_divs;
	}

	float volt2PxHoriz(float voltage, float offset_divs, float vPerDiv) const {

		const float divsHoriz = gridLayout().divsHoriz;
		const float totalVolts = divsHoriz * vPerDiv;

		const float pxPerVolt = box.size.x / totalVolts;
		const float centerX = box.size.x * 0.5f;

		return centerX + voltage * pxPerVolt + (box.size.x/divsHoriz)*offset_divs;
	}

	void draw(const DrawArgs& args) override {
		drawGrid(args);
		//Widget::draw(args); // draw children
	}

	void drawLayer(const DrawArgs& args, const int layer) override {
		if (layer == 1) {
			if (module) {// check if in plugin-browser or in rack.
				nvgSave(args.vg);
				nvgScissor(args.vg, 0, 0, box.size.x, box.size.y);
				if (showPolyMenu) {
					drawPolyMenu(args);
				} else {
					if (module->trigMode == TRIG_MODE_XY) {
						drawAllXY(args);
					} else {
						for (int c = 0; c < 4; c++) {
							drawWaveforms(args, c);
						}
					}
					const int statsBoxes = drawStats(args);
					// After the stats and below those at the top, or their boxes would cover it.
					// (Not drawn in X-Y: there is no pre-trigger there.)
					drawTriggerPosition(args, statsTopHeight(statsBoxes));
					drawTriggerLine(args);
				}
				nvgRestore(args.vg);
			} else {
				drawStaticWaveform(args);
			}
		}
		frame++;
		if (frame > 60) frame = 0;

		/*
		 debug code for jitter of waveforms. Turns out autotime was the reason, it micro adjusted the freq
		 during recording.
		if (frame == 0 && module) {
			float width = box.size.x;
			float timeKnob = module->params[Scope::TIME_PARAM].getValue();

			float timePerDiv = module->getTimeDiv();
			float totalTime = module->gridLayout().divsHoriz * timePerDiv;
			double spp = (totalTime * module->sampleRate) / width;

			// Use %.10f to see tiny microscopic drifts
			INFO("ID: %lld | Width: %.10f | Knob: %.10f | SPP: %.10f | Time/div: %.10f", module->getId(), width, timeKnob, spp, timePerDiv);
		}
		*/
	}

	/// Returns how many stats boxes it drew (see getTextY() for where each goes).
	int drawStats(const DrawArgs& args) const {

		if (!module || module->showStats == STATS_OFF) return 0;

		setupFont(args, FONTSIZE_STATS);

		const int chTrig = module->trigSource;
		if (chTrig >= 4 && module->showStats == STATS_ONE) return 0; // no stats for ext trigger

		int done = 0;

		for (int ch = 0; ch < TRIG_SOURCE_EXT; ch++) {
			if (!module->inputs[Scope::A_INPUT + ch].isConnected()) continue;
			if (module->showStats == STATS_ONE && ch != module->trigSource) continue;

			// limit
			const float timePerDiv_s = module->getTimeDiv();
			const float totalTime = module->gridLayout().divsHoriz * timePerDiv_s;
			int samplesToScan = (int)(totalTime * module->sampleRate);
			if (samplesToScan > BUFFER_SIZE - BUFFER_GUARD) samplesToScan = BUFFER_SIZE - BUFFER_GUARD;
			if (samplesToScan < 1) samplesToScan = 1;

			// Snapshot of the positions for this frame, as running counts (see Scope::writeCount and drawWaveform).
			const uint32_t countWrite = module->writeCount.load();
			const uint32_t countTrigger = module->triggerCount.load();
			const uint32_t countLastTrig = module->lastTriggerCount.load();
			bool bufferFilled = module->bufferFilled.load();
			int idxWrite = int(countWrite & BUFFER_MASK);
			bool idxValid = module->triggerValid.load();
			bool idxLastValid = module->prev_triggerValid.load();

			// start index
			// Stats measure one whole window: what the screen shows, so from the pre-trigger part on (see
			// TRIG_POS_LEFT). A capture can only be used when all its samples are written and none are
			// overwritten yet: its first and last sample are both in the buffer.
			// Otherwise we measure the newest screen-length of samples instead.
			// (Only real triggers have a pre-trigger part, see Scope::lastTriggerFake. countTrigger is only used
			// when it is valid, so real.)
			const uint32_t pre = uint32_t(module->preTriggerSamples(timePerDiv_s));
			const uint32_t countStart = countTrigger - pre;
			const uint32_t countLastStart = countLastTrig - (module->lastTriggerFake.load() ? 0u : pre);
			bool enough = idxValid && Scope::sampleInBuffer(countStart, countWrite, bufferFilled) && Scope::sampleInBuffer(countStart + uint32_t(samplesToScan - 1), countWrite, bufferFilled);
			bool enoughOld = idxLastValid && Scope::sampleInBuffer(countLastStart, countWrite, bufferFilled) && Scope::sampleInBuffer(countLastStart + uint32_t(samplesToScan - 1), countWrite, bufferFilled);

			int startIndex;
			uint32_t startCount;// the count of the sample at startIndex
			if (enough) {
				startIndex = int(countStart & BUFFER_MASK);
				startCount = countStart;
			} else if (enoughOld) {
				startIndex = int(countLastStart & BUFFER_MASK);
				startCount = countLastStart;
			} else {
				// Scanning / Rolling. Right after an unfreeze, only the samples since (see Scope::freshCount).
				int available = bufferFilled ? BUFFER_SIZE - BUFFER_GUARD : idxWrite;
				available = std::min(available, int(module->freshSamples(countWrite)));

				if (samplesToScan > available) samplesToScan = available;

				if (samplesToScan <= 0) continue;

				startIndex = (idxWrite - samplesToScan) & BUFFER_MASK;
				startCount = countWrite - uint32_t(samplesToScan);
			}


			double sum = 0.0;
			double sumSq = 0.0;
			int count = 0;

			int step = 1;
			if (samplesToScan > STATS_DECIMATION_THRESHOLD) step = (int)std::ceil(float(samplesToScan) / STATS_DECIMATION_THRESHOLD);

			int poly = module->polyTrig[ch].load();
			const ScopeBuffer* sb = module->displayBuffer(ch, poly);
			if (sb == nullptr) continue;

			// Min and max of every sample, through the block summaries (see Scope::scanMinMax()), so a short
			// pulse always counts. Average and RMS can do with every step-th sample.
			MinMax mm;
			Scope::scanMinMax(*sb, startCount, 0, samplesToScan, countWrite, bufferFilled, mm);
			const float minV = mm.found ? mm.minV : 0.0f;
			const float maxV = mm.found ? mm.maxV : 0.0f;

			for (int i = 0; i < samplesToScan; i += step) {
				const int idx = (startIndex + i) & BUFFER_MASK;
				const float v = sb->samples[idx];
				sum += v;
				sumSq += double(v)*double(v);
				count++;
			}

			float avg = (count > 0) ? (float)(sum / count) : 0.0f;
			float rms = (count > 0) ? (float)std::sqrt(sumSq / count) : 0.0f;

			// Text box
			float textBoxHeight = STATS_BOX_HEIGHT;
			float margin = 10.0f;
			float textY = getTextY(done, textBoxHeight, 0.0f);
			nvgBeginPath(args.vg);
			nvgRoundedRect(args.vg, 0, textY, box.size.x, textBoxHeight, 0.0f);
			nvgFillColor(args.vg, colorLabels);
			nvgFill(args.vg);

			// Text
			std::vector<std::string> text;

			std::string t1 = string::f("%c Min: %+6.2fV", 'A' + ch, minV);
			text.push_back(t1);

			std::string t2 = string::f("Max: %+6.2fV", maxV);
			text.push_back(t2);

			std::string t3 = string::f("PP: %5.2fV", maxV - minV);
			text.push_back(t3);

			std::string t4 = string::f("AVG: %+6.2f RMS: %5.2f", avg, rms);
			text.push_back(t4);

			std::vector<float> x;
			if (ch == module->trigSource) {
				std::string triggerStatus = module->frozen?"FROZEN"
						:(module->trigFoundTimer > 0.0f?"TRIGGER"
						:(module->holdoffTime_s > 0.0f?"HOLDOFF"
						:(module->recording?"TRIGGER"
						:"SCANNING")));
				text.emplace_back(triggerStatus);

				if (module->autoTimeFrequency_hz > 0.0f) {
					std::string t = string::f("Freq: %7.1f Hz", module->autoTimeFrequency_hz.load());
					text.push_back(t);
				} else {
					text.emplace_back("");
				}
				x = {column0, box.size.x*column1, box.size.x*column2, box.size.x*column3, box.size.x*column4, box.size.x*column5};
			} else {
				x = {column0, box.size.x*column1, box.size.x*column2, box.size.x*column3};
			}
			float y = getTextY(done, textBoxHeight, textBoxHeight*0.5f);

			drawText(args,text,12.0f,y,x,getColor(ch));

			done++;
		}
		return done;
	}

	/// How far down from the top edge the stats boxes reach, when drawStats() drew this many.
	/// They alternate top and bottom (getTextY()): the 1st and 3rd are at the top.
	static float statsTopHeight(const int boxes) {
		if (boxes >= 3) return STATS_BOX_HEIGHT * 2.0f;
		if (boxes >= 1) return STATS_BOX_HEIGHT;
		return 0.0f;
	}

	float getTextY(const int done, const float textBoxHeight, const float margin) const {
		const float height = box.size.y;
		switch (done) {
			case 0: return margin;
			case 1: return height - textBoxHeight + margin;
			case 2: return textBoxHeight + margin;
			case 3: return height - textBoxHeight * 2.0f + margin;
			default: return height * 0.5f;
		}
	}

	/// A small marker on the top edge where the trigger is, when it is not at the left edge (see TRIG_POS_LEFT),
	/// so the part before it is not taken for the start of the sweep. Only while a capture is on screen.
	/// top: where to put it, below any stats boxes at the top (see statsTopHeight()).
	void drawTriggerPosition(const DrawArgs& args, const float top) const {
		if (!module->triggerValid.load()) return;// rolling, a fake trigger (Scope::lastTriggerFake), or nothing captured yet
		const float timePerDiv_s = module->getTimeDiv();
		const double preExact = module->preTriggerExact(timePerDiv_s);
		if (preExact <= 0.0) return;
		const float samplesToDraw = module->gridLayout().divsHoriz * timePerDiv_s * module->sampleRate;
		if (samplesToDraw < 2.0f) return;
		// Where the threshold was crossed: drawWaveform draws it exactly preTriggerExact() samples in, which is
		// exactly 2 divisions or 50% of the width. So the marker stays put whatever the time/div.
		const float x = float(preExact / samplesToDraw) * box.size.x + WAVE_PX_OFFSET;
		NVGcolor color = getColor(module->trigSource);
		color.a *= STROKE_TRIGGER_ALPHA;
		nvgBeginPath(args.vg);
		nvgMoveTo(args.vg, x - 4.0f, top);
		nvgLineTo(args.vg, x + 4.0f, top);
		nvgLineTo(args.vg, x, top + 6.0f);
		nvgClosePath(args.vg);
		nvgFillColor(args.vg, color);
		nvgFill(args.vg);
	}

	void drawTriggerLine(const DrawArgs& args) {
		if (!module) return;

		const float currentLevel = module->thresholdKnob;
		const float currentLevel2 = module->threshold2;

		if (std::abs(currentLevel - lastTrigLevel) > 0.001f) {
			// user is turning knob
			trigVisibilityTimer = 0.5f; // Show for 0.5s at 60fps
			lastTrigLevel = currentLevel;
		}

		if (trigVisibilityTimer > 0.0f) {
			// Decrement Timer (60fps)
			trigVisibilityTimer -= 0.016f;
		} else {
			return;
		}

		const int ch = module->trigSource;

		float scale = SCALE_DEFAULT;
		float offset = 0.0f;

		if (ch < TRIG_SOURCE_EXT) {
			scale = module->scale[ch];
			if (scale < -0.5f) return;
			offset = module->offset[ch];
		} else {
			// If ext trigger then no visuals
			return;
		}

		float y = volt2PxVert(currentLevel, offset, scale);
		float y2 = volt2PxVert(currentLevel2, offset, scale);

		y = clamp(y, 5.0f, box.size.y - 5.0f);
		y2 = clamp(y2, 5.0f, box.size.y - 5.0f);

		// Line
		auto color = getColor(ch);
		color.a *= STROKE_TRIGGER_ALPHA;
		float stroke = std::max(STROKE_TRIGGER, std::abs(y-y2));
		y = (y+y2) * 0.5f;
		drawDashedLine(args.vg, 0.0f, y, box.size.x, y, stroke, color);

		// Label
		nvgFontSize(args.vg, FONTSIZE_TRIGGER);
		nvgFillColor(args.vg, color);
		nvgTextAlign(args.vg, NVG_ALIGN_RIGHT | NVG_ALIGN_BOTTOM);

		char text[32];
		snprintf(text, sizeof(text), "Trig: %.2fV", currentLevel);
		nvgText(args.vg, box.size.x - 5, y - 2, text, nullptr);
	}

	static void drawDashedLine(NVGcontext* vg, float x1, float y1, float x2, float y2, float stroke, NVGcolor color) {
		float dashLen = 5.0f; // Length of the solid part
		float gapLen = 5.0f;  // Length of the empty part

		float dx = x2 - x1;
		float dy = y2 - y1;
		float len = std::hypot(dx, dy);
		float nx = dx / len;
		float ny = dy / len;

		nvgBeginPath(vg);
		nvgStrokeWidth(vg, stroke);
		nvgStrokeColor(vg, color);
		nvgLineCap(vg, NVG_BUTT);

		for (float i = 0; i < len; i += (dashLen + gapLen)) {
			float startX = x1 + nx * i;
			float startY = y1 + ny * i;

			float distRemaining = len - i;
			float currentDash = (distRemaining < dashLen) ? distRemaining : dashLen;

			float endX = startX + nx * currentDash;
			float endY = startY + ny * currentDash;

			nvgMoveTo(vg, startX, startY);
			nvgLineTo(vg, endX, endY);
		}
		nvgStroke(vg);
	}

	void drawGrid(const DrawArgs& args) const {
		// Background (draw even if in module-browser)
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
		nvgFillColor(args.vg, nvgRGB(20, 20, 20));
		nvgFill(args.vg);

		// grid (draw even if in module-browser)
		if (!module || module->showGrid) {
			nvgBeginPath(args.vg);
			nvgStrokeColor(args.vg, nvgRGBA(60, 60, 60, 150));
			nvgStrokeWidth(args.vg, 1.0);
			const GridLayout& layout = gridLayout();
			// vert lines:
			for (int i = 1; i < int(layout.divsHoriz); i++) {
				float x = (box.size.x / layout.divsHoriz) * float(i);
				nvgMoveTo(args.vg, x, 0);
				nvgLineTo(args.vg, x, box.size.y);
			}
			// horiz lines:
			for (int i = 1; i < int(layout.divsVert); i++) {
				float y = (box.size.y / layout.divsVert) * float(i);
				nvgMoveTo(args.vg, 0, y);
				nvgLineTo(args.vg, box.size.x, y);
			}
			nvgStroke(args.vg);
		}

		if (!module) return;

		float yCenter = box.size.y / 2.0f;
		if (module->showBaselines) {
			nvgBeginPath(args.vg);
			nvgStrokeColor(args.vg, colorBaseline);
			nvgStrokeWidth(args.vg, 1.0);
			const float x1 = 0;
			const float x2 = box.size.x;
			for (int ch = 0; ch < 4; ch++) {
				if (module->inputs[Scope::A_INPUT+ch].isConnected() && module->scale[ch] > -0.5f) {
					const float offset = module->offset[ch];
					const float y = volt2PxVert(0.0f, offset, 1.0f);//VPerDiv must not be zero as it's denominator in division.
					if (y >= 0.0f && y <= box.size.y) {
						nvgMoveTo(args.vg, x1, y);
						nvgLineTo(args.vg, x2, y);
					}
				}
			}
			nvgStroke(args.vg);
		}
		if (module->showCenterline) {
			nvgBeginPath(args.vg);
			nvgStrokeColor(args.vg, colorCenterline);
			nvgStrokeWidth(args.vg, 1.0);
			float x1 = 0;
			float x2 = box.size.x;
			nvgMoveTo(args.vg, x1, yCenter);
			nvgLineTo(args.vg, x2, yCenter);
			nvgStroke(args.vg);
		}
	}
};


















struct XYPlotMenu : MenuItem {
	Scope* module{};
	int plotIndex{};

	void step() override {
		if (module) {
			int xSrc = module->xySourceX[plotIndex];
			int ySrc = module->xySourceY[plotIndex];
			const char* chNames[] = {"A", "B", "C", "D", "Off"};

			if (xSrc >= 4 || ySrc >= 4) {
				text = string::f("Plot %d (Off)", plotIndex + 1);
			} else {
				text = string::f("Plot %d (X:%s vs Y:%s)", plotIndex + 1, chNames[xSrc], chNames[ySrc]);
			}
		}
		MenuItem::step();
	}

	Menu* createChildMenu() override {
		Menu* menu = new Menu();

		const char* axes[] = {"X-Axis Source", "Y-Axis Source"};
		const char* channels[] = {"Channel A", "Channel B", "Channel C", "Channel D", "Off"};

		for (int a = 0; a < 2; a++) {
			auto label = new MenuLabel();
			label->text = axes[a];
			menu->addChild(label);

			for (int c = 0; c < 5; c++) {
				Scope* m = module;
				const int plot = plotIndex;
				const int axis = a;// 0 = X, 1 = Y
				menu->addChild(createCheckMenuItem(channels[c], "",
					[=]() { return (axis == 0 ? m->xySourceX : m->xySourceY)[plot] == c; },
					[=]() { (axis == 0 ? m->xySourceX : m->xySourceY)[plot] = c; }));
			}
			if (a == 0) menu->addChild(new MenuSeparator());
		}
		return menu;
	}
};

#ifndef METAMODULE
// Picking CV or audio drawing for a channel from the output its cable comes from (see Scope::cvModeAuto and
// ScopeWidget::step()). Not on MetaModule: it has no cable widgets to find that output with, so there the CV
// buttons are all there is.

enum SignalKind { SIGNAL_UNKNOWN, SIGNAL_CV, SIGNAL_AUDIO };

/// The words of a port name, in upper case, with digits at either end taken off: "Gate 1" gives GATE, and
/// "1V/Oct pitch" gives VOCT and PITCH. '/' and '&' are dropped rather than split on, so V/OCT and S&H stay one
/// word each (VOCT, SH).
static std::vector<std::string> portNameWords(const std::string& name) {
	std::vector<std::string> words;
	std::string word;
	auto finishWord = [&]() {
		size_t first = 0;
		size_t end = word.size();
		while (first < end && std::isdigit((unsigned char) word[first])) first++;
		while (end > first && std::isdigit((unsigned char) word[end - 1])) end--;
		if (end > first) words.push_back(word.substr(first, end - first));
		word.clear();
	};
	for (const char c : name) {
		if (c == '/' || c == '&') continue;
		if (std::isalnum((unsigned char) c)) {
			word += char(std::toupper((unsigned char) c));
		} else {
			finishWord();
		}
	}
	finishWord();
	return words;
}

/// What output portId of module m most likely carries. First by the words of the output's name. If they say
/// nothing (or both), by the module's tags. Both or neither: unknown.
static SignalKind outputSignalKind(Module* m, const int portId) {
	// Words in output names. Not the waveform names (SINE, SAW, SQUARE, TRI...): LFOs and VCOs both have them.
	// Nor PULSE (VCOs) or MOD (ring modulators).
	static const std::set<std::string> cvWords = {
		"GATE", "GATES", "TRIG", "TRIGS", "TRIGGER", "TRIGGERS", "RETRIG", "RETRIGGER",
		"CLOCK", "CLK", "RESET", "RUN", "START", "STOP", "EOC", "EOR",
		"ENV", "ENVELOPE", "EG", "ADSR", "LFO", "CV", "VOCT", "VOCTAVE", "PITCH",
		"STEP", "SEQ", "SEQUENCE", "VEL", "VELOCITY", "PRESSURE", "AFTERTOUCH", "WHEEL",
		"RANDOM", "RND", "SH"};
	static const std::set<std::string> audioWords = {"AUDIO", "WET", "DRY"};
	// Rack's module tags (as tag::getTag() names them). Those that say little either way (Mixer, Utility, VCA,
	// Attenuator, Function generator, Switch...) are in neither.
	static const std::set<std::string> cvTags = {
		"Arpeggiator", "Clock generator", "Clock modulator", "Controller", "Envelope follower",
		"Envelope generator", "Logic", "Low-frequency oscillator", "MIDI", "Quantizer", "Random",
		"Sample and hold", "Sequencer", "Slew limiter"};
	static const std::set<std::string> audioTags = {
		"Chorus", "Compressor", "Delay", "Distortion", "Drum", "Dynamics", "Effect", "Equalizer", "Filter",
		"Flanger", "Granular", "Limiter", "Low-pass gate", "Noise", "Oscillator", "Phaser", "Physical modeling",
		"Recording", "Reverb", "Ring modulator", "Sampler", "Speech", "Synth voice", "Vocoder", "Waveshaper"};

	auto decide = [](const bool cv, const bool audio) {
		if (cv == audio) return SIGNAL_UNKNOWN;
		return cv ? SIGNAL_CV : SIGNAL_AUDIO;
	};

	if (portId >= 0 && portId < (int) m->outputInfos.size() && m->outputInfos[portId]) {
		bool cv = false;
		bool audio = false;
		for (const std::string& word : portNameWords(m->outputInfos[portId]->getName())) {
			if (cvWords.count(word)) cv = true;
			if (audioWords.count(word)) audio = true;
		}
		const SignalKind byName = decide(cv, audio);
		if (byName != SIGNAL_UNKNOWN) return byName;
	}
	if (m->model) {
		bool cv = false;
		bool audio = false;
		for (const int tagId : m->model->tagIds) {
			const std::string tagName = tag::getTag(tagId);
			if (cvTags.count(tagName)) cv = true;
			if (audioTags.count(tagName)) audio = true;
		}
		return decide(cv, audio);
	}
	return SIGNAL_UNKNOWN;
}
#endif

struct ScopeWidget : ModuleWidget {
#ifndef METAMODULE
	// For picking CV or audio from a cable's source (see step()): per channel input, the output its cable came
	// from last (module id and output id). Kept when the cable is pulled, so plugging the same output back in
	// (or Ctrl+Z putting a pulled cable back) picks nothing, and the user's own choice stays.
	int64_t cableSourceModule[4] = {-1, -1, -1, -1};
	int cableSourcePort[4] = {-1, -1, -1, -1};
	// False until the first step(). The cables found then were already there (from the patch, or from a
	// duplicate with cables, which Rack all adds before the first step), so their saved CV/audio stays.
	bool cableSourcesKnown = false;
#endif

	explicit ScopeWidget(Scope* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/ScopeModule.svg")));

		if (box.size.x == 0) {
			// until I create a panel
			box.size = Vec(40 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
		}

		float panelWidth_px = box.size.x;
		float hp = RACK_GRID_WIDTH;
		float margin_mm = 5.0f;

		// Screws
		addChild(createWidget<ScrewStarAutinn>(Vec(hp, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * hp, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(hp, RACK_GRID_HEIGHT - hp)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * hp, RACK_GRID_HEIGHT - hp)));

		// Display
		float displayHeight_px = mm2px(80.0f);
		float margin = mm2px(margin_mm);

		auto* display = createWidget<ScopeDisplay>(Vec(std::round(margin), std::round(margin)));
		display->setSize(Vec(std::round(panelWidth_px - 2 * margin), std::round(displayHeight_px)));
		display->module = module;
		addChild(display);

		// Controls
		float controlTop = margin + displayHeight_px;
		// center for rows
		float yRow1 = controlTop + mm2px(10.0f); // Knobs
		float yRow2 = controlTop + mm2px(28.0f); // inputs / buttons

		// channels
		// evenly on the left side
		float xStart   = 2.0f * hp;
		float xSpacing = 4.0f * hp;

		for (int i = 0; i < 4; i++) {
			float x = xStart + (float(i) * xSpacing);
			addParam(createParamCentered<RoundSmallAutinnKnob>(Vec(x, yRow1), module, Scope::POS_A_PARAM + i));
			addParam(createParamCentered<RoundSmallAutinnKnob>(Vec(x, yRow2-(yRow2-yRow1)/4.0f), module, Scope::SCALE_A_PARAM + i));
			addInput(createInputCentered<InPortAutinn>(Vec(x+HALF_KNOB_SMALL, yRow2+HALF_KNOB_SMALL), module, Scope::A_INPUT + i));
			addParam(createParamCentered<RoundCVButtonSmallAutinn>(Vec(x-HALF_KNOB_SMALL, yRow2+HALF_KNOB_SMALL), module, Scope::CV_OR_AUDIO_PARAM +i));
			// White for CV. Blinks green or red after a cable is plugged in, see Scope::updateLights().
			addChild(createLightCentered<SmallLight<RedGreenBlueLight>>(Vec(x-HALF_KNOB_SMALL + 6, yRow2+HALF_KNOB_SMALL + 12), module, Scope::CV_OR_AUDIO_LIGHT_RGB + 3 * i));
		}

		// Time
		float xTime = 19.0f * hp;
		float xHoldoff = 24.0f * hp;

		// Time
		//addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(xTime, yRow1), module, Scope::TIME_PARAM));
		auto timeKnob = createParamCentered<AutinnArcMidKnob>(Vec(xTime, yRow1), module, Scope::TIME_PARAM);
		timeKnob->setModulation(-2, [module](float cv, float val, float att) {
							return module->autoTimeKnob;
						});
		addParam(timeKnob);

		// holdoff
		addParam(createParamCentered<RoundSmallAutinnKnob>(Vec(xHoldoff, yRow1), module, Scope::HOLDOFF_PARAM));

		// Trigger
		float xTrigLevel = 28.0f * hp;
		float xTrigBtns  = 33.0f * hp - mm2px(7.0f);
		float xExtTrig   = 38.0f * hp;

		// Trig level
		addParam(createParamCentered<RoundSmallAutinnKnob>(Vec(xTrigLevel, yRow1), module, Scope::TRIG_LEVEL_PARAM));
		addChild(createLightCentered<SmallLight<YellowLight>>(Vec(xTrigLevel - HALF_KNOB_MED * 1.25f, yRow1 + HALF_KNOB_MED), module, Scope::TRIG_FOUND_LIGHT));

		// Freeze
		addParam(createParamCentered<RoundButtonSmallAutinn>(Vec(xTrigLevel, yRow2), module, Scope::FREEZE_PARAM));
		addChild(createLightCentered<SmallLight<RedGreenBlueLight>>(Vec(xTrigLevel - 12, yRow2 + 12), module, Scope::FREEZE_LIGHT_RGB));

		// Auto time
		addParam(createParamCentered<RoundButtonSmallAutinn>(Vec(xTime, yRow2), module, Scope::AUTO_TIME_PARAM));
		addChild(createLightCentered<SmallLight<GreenLight>>(Vec(xTime - 12, yRow2 + 12), module, Scope::AUTO_TIME_LIGHT));

		// Debug
		//addParam(createParamCentered<RoundSmallAutinnKnob>(Vec((xHoldoff+xTime)*0.5f, yRow2), module, Scope::DEBUG_1));
		//addParam(createParamCentered<RoundSmallAutinnKnob>(Vec((xHoldoff+xTrigLevel)*0.5f, yRow2), module, Scope::DEBUG_2));

		// Stats
		addParam(createParamCentered<RoundButtonSmallAutinn>(Vec(xHoldoff, yRow2), module, Scope::STATS_PARAM));

		// Trig buttons (grid layout)
		// source, mode
		// edge, light
		float btnSpacingY = mm2px(18.0f/3.0f);// 12mm between them
		float btnLightOffsetX = mm2px(7.0f); // xTrigBtns to light center
		float lightSpacingY = btnLightOffsetX*0.5f;

		addParam(createParamCentered<RoundCycleButtonSmallAutinn>(Vec(xTrigBtns, yRow1), module, Scope::TRIG_SOURCE_PARAM));
		addChild(createLightCentered<LargeLight<RedGreenBlueLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow1), module, Scope::TRIG_SOURCE_LIGHT_RGB));

		addParam(createParamCentered<RoundCycleButtonSmallAutinn>(Vec(xTrigBtns, yRow1 + btnSpacingY*2.0f), module, Scope::TRIG_MODE_PARAM));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow1 + btnSpacingY*2.0f - lightSpacingY), module, Scope::TRIG_MODE_AUTO_LIGHT));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow1 + btnSpacingY*2.0f), module, Scope::TRIG_MODE_NORM_LIGHT));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow1 + btnSpacingY*2.0f + lightSpacingY), module, Scope::TRIG_MODE_SOLO_LIGHT));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow1 + btnSpacingY*2.0f + lightSpacingY*2.0f), module, Scope::TRIG_MODE_XY_LIGHT));

		addParam(createParamCentered<RoundCycleButtonSmallAutinn>(Vec(xTrigBtns, yRow2 + btnSpacingY), module, Scope::TRIG_EDGE_PARAM));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow2 + btnSpacingY), module, Scope::TRIG_EDGE_RISE_LIGHT));
		addChild(createLightCentered<SmallLight<WhiteLight>>(Vec(xTrigBtns + btnLightOffsetX, yRow2 + lightSpacingY + btnSpacingY), module, Scope::TRIG_EDGE_FALL_LIGHT));

		/*
		INFO("Freeze %.0f, %.0f", px2mm(xTrigLevel), px2mm(yRow2));
		INFO("Time %.0f, %.0f", px2mm(xTime), px2mm(yRow1));
		INFO("Holdoff %.0f, %.0f", px2mm(xHoldoff), px2mm(yRow1));
		INFO("Threshold %.0f, %.0f", px2mm(xTrigLevel), px2mm(yRow1));
		INFO("Source %.0f, %.0f", px2mm(xTrigBtns), px2mm(yRow1));
		INFO("Auto %.0f, %.0f", px2mm(xTrigBtns + btnLightOffsetX), px2mm(yRow1 + btnSpacingY*2.0f - lightSpacingY));
		INFO("Norm %.0f, %.0f", px2mm(xTrigBtns + btnLightOffsetX), px2mm(yRow1 + btnSpacingY*2.0f));
		INFO("Single %.0f, %.0f", px2mm(xTrigBtns + btnLightOffsetX), px2mm(yRow1 + btnSpacingY*2.0f + lightSpacingY));
		INFO("Rise %.0f, %.0f", px2mm(xTrigBtns + btnLightOffsetX), px2mm(yRow2 + btnSpacingY));
		INFO("Fall %.0f, %.0f", px2mm(xTrigBtns + btnLightOffsetX), px2mm(yRow2 + lightSpacingY + btnSpacingY));
		*/

		// Ext trigger
		addInput(createInputCentered<InPortAutinn>(Vec(xExtTrig, yRow2), module, Scope::CV_TRIG_EXT_INPUT));

		// Trigger out
		addOutput(createOutputCentered<OutPortAutinn>(Vec(xExtTrig, yRow1), module, Scope::CV_TRIG_OUTPUT));
	}

#ifndef METAMODULE
	/// UI thread. When a cable from another output than before is plugged into a channel input, picks CV or
	/// audio drawing for that channel from that output (see outputSignalKind()), if Scope::cvModeAuto. If it
	/// can't tell, the channel keeps what it had. Either way the CV light then blinks for a moment: green when
	/// picked, red when it couldn't tell.
	void step() override {
		ModuleWidget::step();
		auto* a = dynamic_cast<Scope*>(module);
		if (!a) return;// in the module browser
		for (int ch = 0; ch < 4; ch++) {
			// Only look at the cables after one of this input changed (see Scope::onPortChange()), and on the
			// first step, so we don't search all cables in the rack every frame.
			const bool changed = a->inputCableChanged[ch].exchange(false);
			if (!changed && cableSourcesKnown) continue;

			// The output at the other end of the input's cable, if it has one.
			Module* source = nullptr;
			int sourcePort = -1;
			PortWidget* input = getInput(Scope::A_INPUT + ch);
			if (input && APP->scene && APP->scene->rack) {
				for (CableWidget* cable : APP->scene->rack->getCompleteCablesOnPort(input)) {
					if (cable->outputPort && cable->outputPort->module) {
						source = cable->outputPort->module;
						sourcePort = cable->outputPort->portId;
						break;
					}
				}
			}
			if (!source) continue;// pulled: keep the last source, see cableSourceModule
			if (source->id == cableSourceModule[ch] && sourcePort == cableSourcePort[ch]) continue;// same output as before
			cableSourceModule[ch] = source->id;
			cableSourcePort[ch] = sourcePort;

			if (!cableSourcesKnown || !a->cvModeAuto) continue;
			const SignalKind kind = outputSignalKind(source, sourcePort);
			if (kind != SIGNAL_UNKNOWN) a->cvMode[ch] = (kind == SIGNAL_CV);
			a->cvAutoBlinkRequest[ch] = (kind != SIGNAL_UNKNOWN) ? CV_AUTO_PICKED : CV_AUTO_UNKNOWN;
		}
		cableSourcesKnown = true;
	}
#endif

	void appendContextMenu(Menu* menu) override {
		auto* a = dynamic_cast<Scope*>(module);
		assert(a);

		menu->addChild(new MenuSeparator());
		menu->addChild(createBoolPtrMenuItem("Show grid", "", &a->showGrid));
		menu->addChild(createBoolPtrMenuItem("Show baselines", "", &a->showBaselines));
		menu->addChild(createBoolPtrMenuItem("Show centerline", "", &a->showCenterline));
		menu->addChild(createBoolPtrMenuItem("Show scanline", "", &a->showScanline));

		menu->addChild(new MenuLabel());

		// The slowest setting depends on the grid and the sample rate, so show it, with the sample rate
		// it is for. Without the rate, "1 s/div" on 8 x 20 at 44.1/48 kHz reads as if that grid is never
		// capped, but at 96 kHz and up it is.
		const std::pair<const char*, int> gridChoices[] = {{"Grid  8 x 20 divisions", GRID_8X20}, {"Grid 12 x 30 divisions", GRID_12X30}};
		for (const auto& choice : gridChoices) {
			const int grid = choice.second;
			const float slowest = std::min(std::pow(10.f, TIME_KNOB_MAX), a->maxTimeDiv(grid));
			const float rate_kHz = a->sampleRate.load(std::memory_order_relaxed) / 1000.0f;
			menu->addChild(createCheckMenuItem(string::f("%s (slowest %.2g s/div at %g kHz)", choice.first, slowest, rate_kHz), "",
				[=]() { return a->grid == grid; },
				[=]() { a->grid = grid; }));
		}

		menu->addChild(new MenuLabel());

		// Where the trigger is on the screen: how much shows from before it.
		static const char* const positionNames[NUM_TRIG_POS] = {"Left", "2 div", "50%"};
		const int position = clamp(a->triggerPosition.load(), 0, NUM_TRIG_POS - 1);
		menu->addChild(createSubmenuItem("Trigger position", positionNames[position], [=](Menu* posMenu) {
			for (int pos = 0; pos < NUM_TRIG_POS; pos++) {
				posMenu->addChild(createCheckMenuItem(positionNames[pos], "",
					[=]() { return a->triggerPosition.load() == pos; },
					[=]() { a->triggerPosition.store(pos); }));
			}
		}));

		menu->addChild(createSubmenuItem("Auto-time periods", string::f("%d", a->autoTimePeriods.load()), [=](Menu* periodsMenu) {
			for (int periods : {1, 3, 10, 25, 50}) {
				periodsMenu->addChild(createCheckMenuItem(string::f("%d", periods), "",
					[=]() { return a->autoTimePeriods == periods; },
					[=]() { a->autoTimePeriods = periods; }));
			}
		}));

		menu->addChild(new MenuLabel());

		// Checked = AC coupled (DC blocked).
		menu->addChild(createSubmenuItem("AC Coupling (Block DC)", "", [=](Menu* acMenu) {
			for (int ch = 0; ch < 4; ch++) {
				acMenu->addChild(createBoolMenuItem(string::f("Channel %c", 'A' + ch), "",
					[=]() { return a->acCoupled[ch].load(); },
					[=](bool on) { a->acCoupled[ch].store(on); }));
			}
		}));

#ifndef METAMODULE
		// See Scope::cvModeAuto.
		menu->addChild(createBoolMenuItem("Auto-pick CV/audio when patching", "",
			[=]() { return a->cvModeAuto.load(); },
			[=](bool on) { a->cvModeAuto.store(on); }));
#endif

		menu->addChild(new MenuLabel());

		menu->addChild(createMenuLabel("Polyphony"));
		for (int ch = 0; ch < 4; ch++) {
			menu->addChild(createSubmenuItem(string::f("Channel %c", 'A' + ch), "", [=](Menu* polyMenu) {
				polyMenu->addChild(createMenuLabel("View Channels"));
				for (int p = 0; p < 16; p++) {
					polyMenu->addChild(createBoolMenuItem(string::f("Poly %d", p + 1), "",
						[=]() { return (a->polyViewMask[ch].load() & (1 << p)) != 0; },
						[=](bool on) {
							uint16_t mask = a->polyViewMask[ch].load();
							mask = on ? (mask | (1 << p)) : (mask & ~(1 << p));
							a->polyViewMask[ch].store(mask);
						}));
				}
				polyMenu->addChild(new MenuSeparator());
				polyMenu->addChild(createMenuLabel("Trigger Source"));
				for (int p = 0; p < 16; p++) {
					polyMenu->addChild(createCheckMenuItem(string::f("Poly %d", p + 1), "",
						[=]() { return a->polyTrig[ch].load() == p; },
						[=]() { a->polyTrig[ch].store(p); }));
				}
			}));
		}

		menu->addChild(new MenuSeparator());

		auto xyLabel = new MenuLabel();
		xyLabel->text = "X-Y Plot Routing";
		menu->addChild(xyLabel);

		for (int plot = 0; plot < 2; plot++) {
			auto item = new XYPlotMenu();
			item->rightText = RIGHT_ARROW;
			item->module = a;
			item->plotIndex = plot;
			menu->addChild(item);
		}
	}
};

Model* modelScope = createModel<Scope, ScopeWidget>("Scope40");