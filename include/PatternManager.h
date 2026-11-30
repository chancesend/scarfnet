#pragma once

#include "mesh_types.h"
#include "patterns.h"
#include "palettes.h"
#include "config.h"
#include "transition.h"
#include "pattern_stepper.h"
#include <cstdint>
#include <memory>

namespace Scarfnet
{

struct NodeInfo {
    NodeId nodeId;
    NodeId lastPressId;
    const NodeFlash* flashes;
    int flashCount;
};

// Owns the LED pattern list and tracks which pattern is currently active.
// All pattern changes are driven through this class so state stays consistent.
class PatternManager
{
public:
    typedef std::shared_ptr<PatternManager> Ptr;

    PatternManager();
    ~PatternManager();

    // Returns the name of the currently active pattern.
    std::string getCurrentPattern();

    // Renders the current pattern into leds using the given mesh timestamp and
    // beat state. Returns the strip brightness to show them at (see PatternFcn).
    uint8_t runCurrentPattern(Leds& leds, TimeMs nodeTimeMs, const BeatInfo& beat,
                              const NodeInfo& nodeInfo);

    // Switches to a random pattern (excluding current) and updates the randomizer seed.
    void incrementPattern(Rnd randomizer);
    // Keeps the current pattern but re-seeds the randomizer for a different look.
    void samePatternDifferentRandomizer(Rnd randomizer);
    // Switches to the named pattern with the given randomizer (used when syncing from a remote node).
    // Returns true if the pattern was found and applied, false if the name was unrecognized.
    bool changePatternFromString(const std::string& pattern, Rnd randomizer);

    // Interpolates the current palette toward the target over kPaletteTransitionMs.
    void blendPalette(TimeMs nodeTimeMs);

private:
    // One pattern being rendered, with its own frame. A pattern that builds on
    // its previous frame needs that frame to be only its own: the cross-fade
    // output is composed separately and never written back.
    struct Track {
        PatternList::iterator pattern;
        Rnd            rnd        {0};
        Rnd            localRnd   {0};  // re-randomized locally on each pattern/seed change
        Leds           leds;
        uint8_t        brightness {255};
        PatternStepper stepper;
    };

    void initPatterns();
    void render(Track& track, PatternContext ctx, TimeMs nodeTimeMs, size_t ledCount);

    PatternList _patterns;
    CRGBPalette16 _currentPalette {CRGB::Black};
    CRGBPalette16 _targetPalette {RainbowColors_p};

    Track      _current;
    Track      _previous;  // outgoing pattern, kept until the cross-fade completes
    Transition _patternFade {kPatternTransitionMs};

    // Palette cross-fade: lerp from _prevPalette → _targetPalette over kPaletteTransitionMs.
    // Armed on boot so the palette fades in immediately.
    CRGBPalette16 _prevPalette   {CRGB::Black};
    Transition    _paletteFade   {kPaletteTransitionMs, /*armed=*/true};

    // Recency tracking for biased pattern selection.
    // _lastUsed[i] = _selectCount value when pattern i was last chosen.
    // Weight = (_selectCount - _lastUsed[i] + 1), so older patterns are favoured.
    std::vector<uint32_t> _lastUsed;
    uint32_t              _selectCount {0};


};

};
