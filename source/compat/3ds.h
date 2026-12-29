/* The part of libctru this app uses, on top of libnx (ctru.c), so that the
 * code shared with 3DSpotify builds unchanged.
 *
 * A file that needs libnx too includes <switch.h> FIRST, then this: the
 * names both libraries have are renamed with macros here, after libnx has
 * declared its own. */
#ifndef CTRU_COMPAT_3DS_H
#define CTRU_COMPAT_3DS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef u32 Result;
typedef u32 Handle;

#ifndef R_FAILED
#define R_FAILED(res) ((res) != 0)
#define R_SUCCEEDED(res) ((res) == 0)
#endif
#ifndef U64_MAX
#define U64_MAX UINT64_MAX
#endif
#ifndef BIT
#define BIT(n) (1U << (n))
#endif

/* --- Threads ------------------------------------------------------------
 * Priorities are libctru's (0x18..0x3F, lower runs first, 0x30 the main
 * thread); ctru.c maps them. */
typedef struct ctru_thread *ctru_Thread;
typedef void (*ctru_ThreadFunc)(void *);
#define Thread ctru_Thread
#define ThreadFunc ctru_ThreadFunc
#define threadCreate ctru_threadCreate
#define threadJoin ctru_threadJoin
#define threadFree ctru_threadFree
#define svcGetThreadPriority ctru_svcGetThreadPriority
#ifndef CUR_THREAD_HANDLE
#define CUR_THREAD_HANDLE 0xFFFF8000
#endif

Thread threadCreate(ThreadFunc entry, void *arg, size_t stack_size, int prio,
                    int core_id, bool detached);
Result threadJoin(Thread thread, u64 timeout_ns);
void threadFree(Thread thread);
Result svcGetThreadPriority(s32 *out, Handle handle);
#ifndef __SWITCH_H_INCLUDED_FOR_SLEEP
void svcSleepThread(s64 ns);
#endif

/* --- Locks and events -------------------------------------------------- */
/* A libnx mutex: unlocked is 0, not 1 as in libctru, so a static one needs
 * no initializer. */
typedef u32 LightLock;
void LightLock_Init(LightLock *lock);
void LightLock_Lock(LightLock *lock);
/* 0 when it took the lock. */
int LightLock_TryLock(LightLock *lock);
void LightLock_Unlock(LightLock *lock);

typedef enum { RESET_ONESHOT, RESET_STICKY, RESET_PULSE } ResetType;
typedef struct {
	u32 mutex;
	u32 cond;
	int signaled;
	int sticky;
} LightEvent;
void LightEvent_Init(LightEvent *event, ResetType type);
void LightEvent_Signal(LightEvent *event);
void LightEvent_Clear(LightEvent *event);
void LightEvent_Wait(LightEvent *event);
/* 0 when signaled, 1 on timeout. */
int LightEvent_WaitTimeout(LightEvent *event, s64 timeout_ns);

/* --- Time ---------------------------------------------------------------
 * Monotonic milliseconds: only differences mean anything. Wall-clock time
 * is time(). */
u64 osGetTime(void);
typedef struct {
	u64 start;
	u64 elapsed;
} TickCounter;
void osTickCounterStart(TickCounter *t);
void osTickCounterUpdate(TickCounter *t);
double osTickCounterRead(const TickCounter *t);

/* --- Randomness and identity ------------------------------------------- */
Result psInit(void);
void psExit(void);
Result PS_GenerateRandomBytes(void *out, size_t len);
/* Stable per console: what downloads are bound to. */
Result PS_GetDeviceId(u32 *device_id);
Result PS_GetLocalFriendCodeSeed(u64 *seed);

/* --- SD card ----------------------------------------------------------- */
typedef struct {
	u32 sectorSize;
	u32 clusterSize;
	u32 totalClusters;
	u32 freeClusters;
} FS_ArchiveResource;
#define SYSTEM_MEDIATYPE_SD 1
Result FSUSER_GetArchiveResource(FS_ArchiveResource *out, int media);

/* --- System ------------------------------------------------------------ */
#define aptMainLoop ctru_aptMainLoop
bool aptMainLoop(void);
void aptSetSleepAllowed(bool allowed);
bool aptIsSleepAllowed(void);
void osSetSpeedupEnable(bool on);
bool osIsHeadsetConnected(void);
/* 0..3 bars. */
u8 osGetWifiStrength(void);
Result acInit(void);
void acExit(void);
/* 0 with no Wi-Fi. */
Result ACU_GetWifiStatus(u32 *out);
/* 3 when the console is connected. */
Result ACU_GetStatus(u32 *out);
Result cfguInit(void);
void cfguExit(void);
#define CFG_LANGUAGE_EN 1
#define CFG_LANGUAGE_ES 5
Result CFGU_GetSystemLanguage(u8 *out);
#define socInit ctru_socInit
#define socExit ctru_socExit
/* The buffer is not used: libnx allocates its own. */
Result socInit(u32 *buffer, u32 size);
Result socExit(void);

/* --- Input --------------------------------------------------------------
 * libctru's key bits. The left stick is the Circle Pad; the right stick is
 * the C stick. */
#define KEY_A       BIT(0)
#define KEY_B       BIT(1)
#define KEY_SELECT  BIT(2)
#define KEY_START   BIT(3)
#define KEY_DRIGHT  BIT(4)
#define KEY_DLEFT   BIT(5)
#define KEY_DUP     BIT(6)
#define KEY_DDOWN   BIT(7)
#define KEY_R       BIT(8)
#define KEY_L       BIT(9)
#define KEY_X       BIT(10)
#define KEY_Y       BIT(11)
#define KEY_ZL      BIT(14)
#define KEY_ZR      BIT(15)
/* Switch only: the right stick clicked. */
#define KEY_RSTICK  BIT(16)
#define KEY_TOUCH   BIT(20)
#define KEY_CSTICK_RIGHT BIT(24)
#define KEY_CSTICK_LEFT  BIT(25)
#define KEY_CSTICK_UP    BIT(26)
#define KEY_CSTICK_DOWN  BIT(27)
#define KEY_CPAD_RIGHT BIT(28)
#define KEY_CPAD_LEFT  BIT(29)
#define KEY_CPAD_UP    BIT(30)
#define KEY_CPAD_DOWN  BIT(31)
#define KEY_UP    (KEY_DUP | KEY_CPAD_UP)
#define KEY_DOWN  (KEY_DDOWN | KEY_CPAD_DOWN)
#define KEY_LEFT  (KEY_DLEFT | KEY_CPAD_LEFT)
#define KEY_RIGHT (KEY_DRIGHT | KEY_CPAD_RIGHT)

/* In units (gfx: 1 unit = 3 px of the 1920x1080 canvas), relative to the
 * panel column's origin: negative over the ficha column. */
typedef struct {
	s16 px;
	s16 py;
} touchPosition;

void hidScanInput(void);
u32 hidKeysDown(void);
u32 hidKeysHeld(void);
u32 hidKeysUp(void);
u32 hidKeysDownRepeat(void);
/* In frames. */
void hidSetRepeatParameters(u32 delay, u32 interval);
void hidTouchRead(touchPosition *pos);

/* --- Switch only ------------------------------------------------------- */
/* The system keyboard. False when cancelled. */
bool nx_keyboard(const char *hint, char *out, size_t size);
/* False when the console cannot say. */
bool nx_battery(int *percent, bool *charging);
/* The last input was a finger: button glyphs are hidden. */
bool nx_touch_mode(void);
/* Areas of the canvas, in units, that press a button when touched (the
 * button bar's actions): the finger reads as that key, not as KEY_TOUCH.
 * Each frame drawn registers its own after clearing the last ones. */
void nx_hint_clear(void);
void nx_hint_add(int x, int y, int w, int h, u32 key);
/* While music plays the console neither dims nor sleeps on its own. */
void nx_media_playing(bool playing);
/* True once after waking from sleep, and after coming back to the app. */
bool nx_take_woke(void);
bool nx_take_restored(void);

#endif
