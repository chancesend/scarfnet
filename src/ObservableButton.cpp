#include "ObservableButton.h"
#include "config.h"
#include "log.h"
#include "press_timing.h"

namespace Scarfnet
{

#if SCARFNET_EMBEDDED
// The pin interrupt records the first falling edge since the poll last saw the
// button released; the poll decides whether it was a real press.
static portMUX_TYPE      sEdgeMux  = portMUX_INITIALIZER_UNLOCKED;
static volatile bool     sHaveEdge = false;
static volatile uint32_t sEdgeMs   = 0;

static void IRAM_ATTR onButtonEdge()
{
    portENTER_CRITICAL_ISR(&sEdgeMux);
    if (!sHaveEdge) {
        sEdgeMs   = millis();
        sHaveEdge = true;
    }
    portEXIT_CRITICAL_ISR(&sEdgeMux);
}

ButtonReading ObservableButton::pollHardware()
{
    const uint32_t now        = millis();
    const bool     rawPressed = digitalRead(_buttonPin) == LOW;
    ButtonReading  reading    = _debouncer.sample(rawPressed, now);

    portENTER_CRITICAL(&sEdgeMux);
    const bool     haveEdge = sHaveEdge;
    const uint32_t edgeMs   = sEdgeMs;
    if (!rawPressed) sHaveEdge = false;  // re-arm for the next press
    portEXIT_CRITICAL(&sEdgeMux);

    if (reading.wasJustPressed)
        reading.pressedAtMs = pressTimeMs(haveEdge, edgeMs, _prevPollMs, now);
    _prevPollMs = now;
    return reading;
}

ObservableButton::ObservableButton(Scheduler* scheduler, uint8_t buttonPin)
    : _scheduler(scheduler),
      _pollFn([this]() { return pollHardware(); }),
      _taskCheckButtonEvent(kButtonPollIntervalMs, TASK_FOREVER,
                            [this]() { this->checkButtonEvent(); }),
      _buttonPin(buttonPin)
{
    Scarfnet::log("ObservableButton::ObservableButton()");
}
#endif

#if !SCARFNET_EMBEDDED
ObservableButton::ObservableButton(Scheduler* scheduler, PollFn pollFn)
    : _scheduler(scheduler),
      _pollFn(std::move(pollFn)),
      _taskCheckButtonEvent(kButtonPollIntervalMs, TASK_FOREVER,
                            [this]() { this->checkButtonEvent(); })
{
}
#endif

void ObservableButton::setup()
{
#if SCARFNET_EMBEDDED
    pinMode(_buttonPin, INPUT);
    attachInterrupt(digitalPinToInterrupt(_buttonPin), onButtonEdge, FALLING);
#endif
    _scheduler->addTask(_taskCheckButtonEvent);
    _taskCheckButtonEvent.enable();
}

void ObservableButton::checkButtonEvent()
{
    const ButtonReading reading = _pollFn();

    // Fire eDown on the press edge so callers that need the down timestamp
    // (e.g. tap-tempo) don't have to wait for the release.
    if (reading.wasJustPressed) {
        _lastDownMs = reading.pressedAtMs;
        onEvent(Event::eDown);
    }

    const auto smEvent = _sm.update(reading);

    switch (smEvent) {
        case ButtonStateMachine::Event::Press:
            Scarfnet::log("Button short press!");
            onEvent(Event::ePress);
            break;
        case ButtonStateMachine::Event::LongPress:
            Scarfnet::log("Button long press!");
            onEvent(Event::eLongPress);
            break;
        case ButtonStateMachine::Event::ExtraLongPress:
            Scarfnet::log("Button extra-long press!");
            onEvent(Event::eExtraLongPress);
            break;
        case ButtonStateMachine::Event::None:
            break;
    }
}

}
