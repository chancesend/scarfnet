#include "patterns.h"
#include "log.h"

#include <cstdio>
#include <string>

namespace Scarfnet {

// Marks a pattern that builds on its previous frame (see NamedPattern::stepped).
static constexpr bool kStepped = true;

PatternList getPatternList()
{
    Scarfnet::log("getPatternList()");
    PatternList patterns;

    patterns.push_back({"pride", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        pride(leds, ctx.timeMs, ctx.palette, ctx.beat, ctx.rnd, ctx.localRnd);
    }, kStepped});

    patterns.push_back({"confetti", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        uint8_t fadeSpeed = rndRange(ctx.rnd,  1,  25);  // lower = slower fade
        uint16_t popChance = rndRange(ctx.rnd,  0, 100);  // % chance a pixel pops per tick
        // On beat: saturate pop chance for a dense burst, then let it decay normally.
        if (ctx.beat.isOnBeat(80)) popChance = 400;
        if (ctx.beat.isOnBar(120)) popChance = 800;
        confetti(leds, ctx.timeMs, ctx.palette, fadeSpeed, popChance);
    }, kStepped});

    patterns.push_back({"firework", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        firework(leds, ctx);
    }, kStepped});

    patterns.push_back({"colorwaves", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        colorwaves(leds, ctx);
    }, kStepped});

    patterns.push_back({"fractal", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        // Use localRnd so each scarf has a stable, unique grain that differs from its peers.
        uint8_t spatialScale = rndRange(ctx.localRnd, 4, 14);
        fractal(leds, ctx.timeMs, ctx.palette, ctx.beat, spatialScale, ctx.rnd);
    }});

    patterns.push_back({"cylon", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        cylon(leds, ctx);
    }});

    patterns.push_back({"breathe", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        int32_t periodMs = rndRange16(ctx.rnd, 20, 80) * 100;  // breath cycle: 2–8 s
        uint8_t hueSpeed = rndRange(ctx.rnd, 50, 200);         // larger = slower color drift
        breathe(leds, stripBrightness, ctx.timeMs, ctx.palette, ctx.beat, periodMs, hueSpeed, ctx.rnd);
    }});

    patterns.push_back({"sparkle", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        sparkle(leds, ctx);
    }, kStepped});

    patterns.push_back({"dance", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        uint8_t hueSpeed    = rndRange(ctx.rnd, 80, 220);   // color drift rate
        uint8_t macroPeriod = (ctx.rnd & 1) ? 64 : 32;     // wild window every 32 or 64 beats
        dance(leds, ctx.timeMs, ctx.palette, ctx.beat, hueSpeed, macroPeriod, ctx.localRnd);
    }, kStepped});

    patterns.push_back({"generative", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        // ctx.rnd offsets the macro vibe signals → different 20-min trajectory each press.
        // ctx.localRnd provides per-device spatial/phase offsets.
        generative(leds, ctx.timeMs, ctx.palette, ctx.beat, ctx.rnd, ctx.localRnd);
    }, kStepped});

    patterns.push_back({"beat", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        beat(leds, ctx.timeMs, ctx.palette, ctx.beat, ctx.rnd, ctx.localRnd);
    }, kStepped});

    patterns.push_back({"digital", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        digital(leds, ctx.timeMs, ctx.palette, ctx);
    }});

    patterns.push_back({"debug", [](Leds& leds, const PatternContext& ctx, uint8_t& stripBrightness) {
        debug(leds, ctx);
    }, kStepped});

    std::string line = "Pattern list (" + std::to_string(patterns.size()) + " patterns): ";
    for (auto& pattern : patterns)
        line += pattern.name + ", ";
    Scarfnet::log(line.c_str());

    return patterns;
}

} // namespace Scarfnet
