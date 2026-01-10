#ifndef __plat_liteos_h__
#define __plat_liteos_h__

#include "basedef.h"

#if defined(__LITEOS__)

#include <stdio.h>
//#include <string.h>
//#include <stdlib.h>
#include <los_base.h>
#include <los_event.h>
#include <los_membox.h>
#include <los_queue.h>
#include <los_sem.h>
#include <los_sys.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/uio.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <dirent.h>
#include <unistd.h>

#define _ASSERT(x)

/* file system */
#define SA_FILE FILE
#define SA_fopen  fopen
#define SA_fclose fclose
#define SA_fread  fread
#define SA_fwrite fwrite
#define SA_fseek  fseek
#define SA_rewind(fp) rewind(fp)
#define SA_ftell(fp)  ftell(fp)
#define SA_feof(fp) feof(fp)
#define SA_remove remove
#define SA_rmdir(path) rmdir(path)
#define SA_fflush(fp) fflush(fp)
#define SA_fprintf fprintf
#define SA_setbuffer(fp, buff, size) setbuffer(fp, buff, size)
#define SA_sync() sync()

#define SA_DECL_FGETS_BUFFER(buff, size)
#define SA_fgets(buff, size, fp) fgets(buff, size, fp)

#define SA_srand(x) srandom(x)
#define SA_rand() random()


#ifdef __cplusplus
extern "C" {
#endif


#define SA_Perror(x)

#define SA_INFINITE LOS_WAIT_FOREVER

/*
 * Synchronous Objects: Mutex
 */
typedef EVENT_CB_S SA_EVENT;

//每个EVENT_CB_S只处理单一事件
#define SA_EventInit(x) LOS_EventInit(&x)
#define SA_EventUninit(x) LOS_EventDestroy(&x)
#define SA_EventSet(x) LOS_EventWrite(&x, 0x01)
#define SA_ResetEvent(x) LOS_EventClear(&x, 0x01)
#define SA_EventWait(x) LOS_EventRead(&x, 0x01, LOS_WAITMODE_AND|LOS_WAITMODE_CLR, SA_INFINITE)
static SA_BOOL liteos_EventWaitTimed(EVENT_CB_S *e, UINT32 wait_ms) {
    return LOS_EventRead(e, 0x01, LOS_WAITMODE_AND|LOS_WAITMODE_CLR, wait_ms==SA_INFINITE?LOS_WAIT_FOREVER:LOS_MS2Tick(wait_ms));
}
#define SA_EventWaitTimed(e, /*UINT32*/ wait_ms) liteos_EventWaitTimed(&e, wait_ms)

#if 0
#define SA_MUTEX UINT32
#define SA_MutexInit(x) LOS_MuxCreate(x)
#define SA_MutexUninit(x) LOS_MuxDelete(x)
#define SA_MutexLock(x) LOS_MuxPend(x, LOS_WAIT_FOREVER);
#define SA_MutexUnlock(x) LOS_MuxPost(x)

#define SA_SPIN UINT32
#define SA_SpinInit(x) LOS_MuxCreate(x)
#define SA_SpinUninit(x) LOS_MuxDelete(x)
#define SA_SpinLock(x) LOS_MuxPend(x, LOS_WAIT_FOREVER);
#define SA_SpinUnlock(x) LOS_MuxPost(x)
#else
#define SA_MUTEX pthread_mutex_t
#define SA_DEFINEMUTEX(x) pthread_mutex_t x = PTHREAD_MUTEX_INITIALIZER
#define SA_MutexInit(x) pthread_mutex_init(&x, NULL)
#define SA_MutexUninit(x) pthread_mutex_destroy(&x)
#define SA_MutexLock(x) pthread_mutex_lock(&x)
#define SA_MutexUnlock(x) pthread_mutex_unlock(&x)
#endif

typedef sem_t SA_SEM;

#define SA_SemInit(x, init_value) sem_init(&x, 0, init_value)
#define SA_SemUninit(x)	    sem_destroy(&x)
#define SA_SemWait(x) sem_wait(&x)
#define SA_SemPost(x) sem_post(&x)

/*
 * Thread
 */
#define SA_HTHREAD pthread_t
//#define SA_HTHREAD_NULL	0
#define SA_HTHREAD_IS_VALID(h) (h)
#define SA_HTHREAD_CLEAR(h) h = 0
#define SA_THREAD_RETTYPE void *
#define SA_THREAD_RETVALUE(r) (void*)(r)
typedef SA_THREAD_RETTYPE (*SA_ThreadRoutine)(void*);

#define DECL_THREAD(func, param) void *func(void *param)
#define RET_THREAD(v) return (void*)v

SA_THREAD_RETTYPE SA_ThreadWaitUntilTerminate(SA_HTHREAD hThread);
#define SA_ThreadGetCurrentHandle() pthread_self()
#define SA_ThreadCloseHandle(hThread) pthread_detach(hThread)

SA_HTHREAD liteos_ThreadCreateWithStackSize(SA_ThreadRoutine routine, void *arg, int stack_size);
#define SA_ThreadCreateWithStackSize(handle, routine, arg, stack_size, name) (handle = liteos_ThreadCreateWithStackSize(routine, arg, stack_size))
#define SA_ThreadCreate(handle, routine, arg, name) (handle = liteos_ThreadCreateWithStackSize(routine, arg, 0))
#define SA_SET_CURRENT_THREAD_NAME(name) prctl(PR_SET_NAME, name)

#define SA_ThreadSuspend(t) LOS_TaskSuspend((UINT32)t)
#define SA_ThreadResume(t) LOS_TaskResume((UINT32)t)
/*
 * Time
 */
#define SA_GetTickCount() LOS_TickCountGet()
#define SA_Sleep(x) msleep(x) //do { LOS_TaskDelay(LOS_Tick2MS(x)); } while(0)
#define SA_Tick2Ms(tick) LOS_Tick2MS(tick)
time_t SA_time(time_t *t);

typedef UINT32 SA_HQUEUE;
SA_BOOL SA_QueueCreate(SA_HQUEUE *pHQueue);
SA_BOOL SA_QueueDestroy(SA_HQUEUE hQueue);
int SA_QueueWrite(SA_HQUEUE hQueue, const void *mem, int size);
int SA_QueueRead(SA_HQUEUE hQueue, void *mem, int size);
int SA_QueueReadTimed(SA_HQUEUE hQueue, void *mem, int size, unsigned int timeout);

#ifdef _DEBUG
    #define dbg_msg printf
	#define PRINTF printf
void dbg_bin(const char *title, const void *p, int size);
#else
	#define dbg_msg(fmt, args...)
    #define dbg_bin(x,y,z)
#endif

int SA_GetFileLength(const char *path);
SA_BOOL SA_FileExisted(const char *path);


//typedef mode_t SA_FATTR;
/* return: 0:ok; -1:failed */
int SA_GetFileAttr(const char  *path, int *attr);
#define SA_ISREG(attr) S_ISREG(attr)
#define SA_ISDIR(attr) S_ISDIR(attr)

#include <dirent.h>
#include <sys/vfs.h>

//Get total/free space. Unit: M
int SA_GetDiskSpace(const char *root_path, uint32_t *total, uint32_t *free);

typedef DIR *SA_DIRSCAN;
typedef struct dirent * SA_DENTRY;
/*
SA_HFSCAN SA_OpenDir(const char *dir);
void SA_CloseDir(SA_HFSCAN handle);
SA_DENTRY SA_ReadDir(SA_HFSCAN handle);
*/
/** SA_BOOL SA_ScanBegin(SA_DIRSCAN scan, const char *path); */
#define SA_ScanBegin(scan, path) (scan = opendir(path))
#define SA_ScanBegin_(scan, path, ext) (scan = opendir(path))
#define SA_ScanEnd(scan) closedir(scan)
#define SA_ScanNext(scan, de) (de = readdir(scan))

//de: SA_HDENTRY
#define SA_DENAME(de) de->d_name

#ifdef __cplusplus
}
#endif

#endif //__LITE_OS__
#endif	//#ifndef __plat_liteos_h__
