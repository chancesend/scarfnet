#include <unity.h>

// The real pattern list. debug.cpp and cylon.cpp are compiled into other test
// translation units, so they're linked rather than included here.
#include "../../../src/log.cpp"
#include "../../../src/patterns.cpp"
#include "../../../src/patterns/beat.cpp"
#include "../../../src/patterns/breathe.cpp"
#include "../../../src/patterns/colorwaves.cpp"
#include "../../../src/patterns/confetti.cpp"
#include "../../../src/patterns/dance.cpp"
#include "../../../src/patterns/digital.cpp"
#include "../../../src/patterns/firework.cpp"
#include "../../../src/patterns/fractal.cpp"
#include "../../../src/patterns/generative.cpp"
#include "../../../src/patterns/pride.cpp"
#include "../../../src/patterns/sparkle.cpp"

#include <pattern_stepper.h>

#include <cstdlib>

using namespace Scarfnet;

static const uint16_t kBeatMs = 500;  // tap tempo running, so beat-driven layers fire

static PatternContext contextAt(TimeMs t)
{
    PatternContext ctx = {};
    ctx.timeMs      = t;
    ctx.palette     = RainbowColors_p;
    ctx.rnd         = 0x1234;
    ctx.localRnd    = 0x5678;
    ctx.beat        = BeatInfo(kBeatMs, (uint16_t)(t % kBeatMs), (uint16_t)(t / kBeatMs));
    ctx.nodeId      = 42;
    ctx.lastPressId = 42;  // debug's "in control" sparkle
    return ctx;
}

static bool same(const Leds& a, const Leds& b)
{
    for (size_t i = 0; i < a.size(); ++i)
        if (!(a[i] == b[i])) return false;
    return true;
}

// A stepped pattern driven at `frameMs` from t0 to t1 (both tick-aligned).
static Leds runStepped(const NamedPattern& p, uint32_t frameMs, TimeMs t0, TimeMs t1)
{
    srand(1234);
    Leds leds(kNumLeds, CRGB::Black);
    PatternStepper stepper;
    auto render = [&](TimeMs tick) {
        uint8_t brightness = 255;
        p.render(leds, contextAt(tick), brightness);
    };
    for (TimeMs t = t0; t < t1; t += frameMs) stepper.advance(t, render);
    stepper.advance(t1, render);
    return leds;
}

void test_pattern_timing_stepped_patterns_ignore_refresh_rate()
{
    const TimeMs t0 = 6666 * kPatternStepMs, t1 = t0 + 400 * kPatternStepMs;  // 6 s incl. beats and phrases
    const uint32_t periods[] = {5, 7, 15, 33};
    int stepped = 0;
    for (const NamedPattern& p : getPatternList()) {
        if (!p.stepped) continue;
        ++stepped;
        const Leds reference = runStepped(p, periods[0], t0, t1);
        for (uint32_t frameMs : periods)
            TEST_ASSERT_TRUE_MESSAGE(same(reference, runStepped(p, frameMs, t0, t1)), p.name.c_str());
    }
    TEST_ASSERT_EQUAL_INT(9, stepped);
}

// Renders `p` at t from a given previous frame and RNG state.
static Leds renderFrom(const NamedPattern& p, TimeMs t, CRGB previous, unsigned seed, uint8_t& brightness)
{
    srand(seed);
    Leds leds(kNumLeds, previous);
    brightness = 255;
    p.render(leds, contextAt(t), brightness);
    return leds;
}

static bool dependsOnState(const NamedPattern& p, TimeMs t)
{
    uint8_t bA, bB;
    // Different RNG state at every t, so a pattern's random draws get a fair chance to differ.
    Leds a = renderFrom(p, t, CRGB::Black, 2 * t + 1, bA);
    Leds b = renderFrom(p, t, CRGB(123, 45, 67), 2 * t + 2, bB);
    return !same(a, b) || bA != bB;
}

void test_pattern_timing_unstepped_patterns_are_stateless()
{
    // A pattern rendered every refresh must not build on its previous frame or
    // draw random numbers, or its speed would depend on the refresh rate.
    for (const NamedPattern& p : getPatternList()) {
        if (p.stepped) continue;
        for (TimeMs t = 100000; t < 106000; t += 7)
            TEST_ASSERT_FALSE_MESSAGE(dependsOnState(p, t), p.name.c_str());
    }
}

void test_pattern_timing_stepped_patterns_need_it()
{
    // And each stepped pattern does depend on that state at some point.
    for (const NamedPattern& p : getPatternList()) {
        if (!p.stepped) continue;
        bool depends = false;
        for (TimeMs t = 100000; t < 106000 && !depends; t += 7) depends = dependsOnState(p, t);
        TEST_ASSERT_TRUE_MESSAGE(depends, p.name.c_str());
    }
}

void pattern_timing_tests()
{
    RUN_TEST(test_pattern_timing_stepped_patterns_ignore_refresh_rate);
    RUN_TEST(test_pattern_timing_unstepped_patterns_are_stateless);
    RUN_TEST(test_pattern_timing_stepped_patterns_need_it);
}
