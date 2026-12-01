#include "log.h"

#include <stdio.h>
#include <stdarg.h>

#if SCARFNET_EMBEDDED
#include "config.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/ringbuf.h>
#include <freertos/task.h>
#include <atomic>
#endif

namespace Scarfnet
{

#if SCARFNET_EMBEDDED

static RingbufHandle_t       sRing    = nullptr;
static TaskHandle_t          sWriter  = nullptr;
static std::atomic<uint32_t> sDropped {0};
// Lines queued and lines written; equal once the writer has caught up.
static std::atomic<uint32_t> sQueued  {0};
static std::atomic<uint32_t> sWritten {0};

static void writerTask(void*)
{
    for (;;) {
        size_t len = 0;
        char* line = (char*)xRingbufferReceive(sRing, &len, portMAX_DELAY);
        if (!line) continue;
        fwrite(line, 1, len, stdout);
        vRingbufferReturnItem(sRing, line);
        uint32_t dropped = sDropped.exchange(0);
        if (dropped)
            printf("[T+%lu] [LOG] %u line(s) dropped — log buffer full\n", millis(), (unsigned)dropped);
        fflush(stdout);
        ++sWritten;
    }
}

void logBegin()
{
    if (sRing) return;
    sRing = xRingbufferCreate(kLogBufferBytes, RINGBUF_TYPE_NOSPLIT);
    if (!sRing) return;  // stay on direct writes
    xTaskCreatePinnedToCore(writerTask, "log", kLogTaskStackBytes, nullptr,
                            kLogTaskPriority, &sWriter, kLogTaskCore);
}

void logFlush(uint32_t timeoutMs)
{
    if (!sRing) { fflush(stdout); return; }
    const uint32_t start = millis();
    while (sWritten != sQueued && millis() - start < timeoutMs)
        delay(1);
    fflush(stdout);
}

void log( const char *msg , ... )
{
    char line[kLogLineBytes];
    int n = snprintf(line, sizeof line, "[T+%lu] ", millis());
    va_list args;
    va_start( args, msg );
    int body = vsnprintf(line + n, sizeof line - n, msg, args);
    va_end( args );
    if (body > 0) n += body;
    if (n > (int)sizeof line - 2) {  // truncated: mark it, keep the newline
        n = sizeof line - 2;
        line[n - 1] = '~';
    }
    line[n++] = '\n';

    if (!sRing) {
        fwrite(line, 1, n, stdout);
        return;
    }
    ++sQueued;
    if (xRingbufferSend(sRing, line, n, 0) != pdTRUE) {
        --sQueued;
        ++sDropped;
    }
}

#else

void log( const char *msg , ... ) { (void)msg; }  // suppress output in native/sim builds
void logBegin() {}
void logFlush( uint32_t ) {}

#endif

}
