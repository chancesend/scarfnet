#include "PatternManager.h"
#include "config.h"
#include "log.h"

#include <algorithm>
#include <string>


namespace Scarfnet {

PatternManager::PatternManager()
{
    initPatterns();
    _previous.pattern = _patterns.begin();
}

PatternManager::~PatternManager()
{
    
}

std::string PatternManager::getCurrentPattern()
{
    return _current.pattern->name;
}

void PatternManager::render(Track& track, PatternContext ctx, TimeMs nodeTimeMs, size_t ledCount)
{
    if (track.leds.size() != ledCount) track.leds.assign(ledCount, CRGB::Black);
    ctx.rnd      = track.rnd;
    ctx.localRnd = track.localRnd;
    auto renderAt = [&](TimeMs atMs) {
        ctx.timeMs = atMs;
        uint8_t brightness = 255;
        track.pattern->render(track.leds, ctx, brightness);
        track.brightness = brightness;
    };
    if (track.pattern->stepped) track.stepper.advance(nodeTimeMs, renderAt);
    else                        renderAt(nodeTimeMs);
}

uint8_t PatternManager::runCurrentPattern(Leds& leds, TimeMs nodeTimeMs, const BeatInfo& beat,
                                          const NodeInfo& nodeInfo)
{
    PatternContext ctx;
    ctx.timeMs      = nodeTimeMs;
    ctx.palette     = _currentPalette;
    ctx.beat        = beat;
    ctx.nodeId      = nodeInfo.nodeId;
    ctx.lastPressId = nodeInfo.lastPressId;
    ctx.flashCount  = nodeInfo.flashCount;
    for (int i = 0; i < nodeInfo.flashCount; i++) ctx.recentFlashes[i] = nodeInfo.flashes[i];

    render(_current, ctx, nodeTimeMs, leds.size());

    // Cross-fade: blend outgoing pattern into incoming over kPatternTransitionMs.
    uint8_t blendAmt;
    if (_patternFade.step(nodeTimeMs, blendAmt)) {
        render(_previous, ctx, nodeTimeMs, leds.size());
        // The two may want different strip brightness: bake each into its
        // pixels for the short fade. 0 = all outgoing, 255 = all incoming.
        for (size_t i = 0; i < leds.size(); ++i) {
            CRGB prev = _previous.leds[i]; prev.nscale8_video(_previous.brightness);
            CRGB cur  = _current.leds[i];  cur.nscale8_video(_current.brightness);
            leds[i] = blend(prev, cur, blendAmt);
        }
        return 255;
    }

    std::copy(_current.leds.begin(), _current.leds.end(), leds.begin());  // in place: FastLED holds leds.data()
    return _current.brightness;
}

void PatternManager::initPatterns()
{
    Scarfnet::log("initPatterns()");
    _patterns = getPatternList();
    _current.pattern = _patterns.begin();
    _lastUsed.assign(_patterns.size(), 0);
    _selectCount = 0;
}

void PatternManager::incrementPattern(Rnd randomizer)
{
    // Weighted random selection biased toward patterns not seen recently.
    // Weight for each candidate = (_selectCount - _lastUsed[i] + 1), so a pattern
    // unseen for N presses has (N+1)x the weight of one just shown. All patterns
    // start equal (weight 1) and the current pattern is always excluded.
    size_t n   = _patterns.size();
    size_t cur = (size_t)(_current.pattern - _patterns.begin());

    uint32_t totalWeight = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i == cur) continue;
        totalWeight += (_selectCount - _lastUsed[i] + 1);
    }

    uint32_t pick  = (uint32_t)randomizer % totalWeight;
    uint32_t accum = 0;
    size_t   chosen = (cur + 1) % n;  // fallback: next pattern
    for (size_t i = 0; i < n; ++i) {
        if (i == cur) continue;
        accum += (_selectCount - _lastUsed[i] + 1);
        if (pick < accum) { chosen = i; break; }
    }

    _selectCount++;
    _lastUsed[chosen] = _selectCount;

    auto newPattern = _patterns.begin() + (ptrdiff_t)chosen;
    Scarfnet::log("Scarf::incrementPattern(). Changing pattern to %s", newPattern->name.c_str());
    changePatternFromString(newPattern->name, randomizer);
}

void PatternManager::samePatternDifferentRandomizer(Rnd randomizer)
{
    Scarfnet::log("Scarf::samePatternDifferentRandomizer(). Keeping pattern at %s", _current.pattern->name.c_str());
    changePatternFromString(_current.pattern->name, randomizer);
}

bool PatternManager::changePatternFromString(const std::string &pattern, Rnd randomizer)
{
    auto found = std::find_if(_patterns.begin(), _patterns.end(), [pattern](const NamedPattern &it) -> bool
                                { return (pattern == it.name); });
    if (found != _patterns.end())
    {
        // The outgoing pattern keeps its frame and timing through the fade; the
        // incoming one starts from that frame (as a stateful pattern always has).
        _previous = _current;
        _patternFade.begin();

        _prevPalette    = _currentPalette;
        _paletteFade.begin();

        _current.pattern  = found;
        _current.rnd      = randomizer;
        _current.localRnd = (Rnd)random16();  // fresh per-device seed; varies between scarves
        _current.stepper.reset();
        _targetPalette    = getColorPalette(randomizer);
        Scarfnet::log("Changing pattern: %s (randomizer %i localRnd %u palette=%s)",
                      found->name.c_str(), _current.rnd, _current.localRnd,
                      getPaletteName(_current.rnd));
        return true;
    }
    else
    {
        Scarfnet::log("Pattern: %s not found — ignoring update", pattern.c_str());
        return false;
    }
}

void PatternManager::blendPalette(TimeMs nodeTimeMs)
{
    uint8_t amt;
    if (!_paletteFade.step(nodeTimeMs, amt)) {
        _currentPalette = _targetPalette;  // finished (or idle): settle on target
        return;
    }

    // Direct time-based lerp across all 48 palette bytes.
    uint8_t* cur  = (uint8_t*)&_currentPalette;
    uint8_t* prev = (uint8_t*)&_prevPalette;
    uint8_t* tgt  = (uint8_t*)&_targetPalette;
    for (int i = 0; i < 48; ++i)
        cur[i] = lerp8by8(prev[i], tgt[i], amt);
}

}
