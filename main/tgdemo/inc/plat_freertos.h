#ifndef __plat_freertos_h__
#define __plat_freertos_h__

/* V9.0.0s and above */

#include "basedef.h"

#define SA_FILE void

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#elif defined(__EC71X__)
#include "task.h"
#include "semphr.h"
#else
#include "FreeRTOS.h"
#include "FreeRTOS/task.h"
#include "FreeRTOS/semphr.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define SA_srand(x) srandom(x)
#define SA_rand() random()


#define SA_INFINITE 0xffffffff

/*
 * Event
 */
typedef StaticSemaphore_t SA_EVENT;

#define SA_EventInit(x) xSemaphoreCreateBinaryStatic(&x)
#define SA_EventUninit(x)
#define SA_EventSet(x) xSemaphoreGive((SemaphoreHandle_t)&x)
#define SA_EventWait(x) xSemaphoreTake((SemaphoreHandle_t)&x, portMAX_DELAY)
static SA_BOOL _FreeRtos_EventWaitTimed(SA_EVENT *e, uint32_t wait_ms)
{
    return xSemaphoreTake((SemaphoreHandle_t)e, wait_ms==SA_INFINITE?portMAX_DELAY:pdMS_TO_TICKS(wait_ms)) == pdPASS;
}
#define SA_EventWaitTimed(x, wait_ms) _FreeRtos_EventWaitTimed(&x, wait_ms)

/*
 * Mutex
 */
typedef StaticSemaphore_t SA_MUTEX;

#define SA_MutexInit(x) xSemaphoreCreateMutexStatic(&x)
#define SA_MutexUninit(x)
#define SA_MutexLock(x) xSemaphoreTake((SemaphoreHandle_t)&x, portMAX_DELAY)
#define SA_MutexTryLock(x) xSemaphoreTake((SemaphoreHandle_t)&x, 0)
#define SA_MutexUnlock(x) xSemaphoreGive((SemaphoreHandle_t)&x)

/*
 * Semaphore
 */
typedef StaticSemaphore_t SA_SEM;

#define SA_SemInit(x, init_val) do { xSemaphoreCreateMutexStatic(&x); int i; for(i=0; i<init_val; i++) xSemaphoreGive((SemaphoreHandle_t)&x); }while(0)
#define SA_SemUninit(x)
#define SA_SemWait(x) xSemaphoreTake((SemaphoreHandle_t)&x, portMAX_DELAY)
#define SA_SemPost(x) xSemaphoreGive((SemaphoreHandle_t)&x)

#include "plat_freertos_thread.h"

/*
 * Time
 */
#define SA_GetTickCount() xTaskGetTickCount()
#define SA_Sleep(ms) vTaskDelay(pdMS_TO_TICKS(ms))
#define SA_Tick2Ms(tick) ((tick)*1000U/configTICK_RATE_HZ)

#define SA_time(t) time(t)


//#define SA_srand(x) srand(x)
//#define SA_rand() rand()

#ifdef __cplusplus
}
#endif

#endif

