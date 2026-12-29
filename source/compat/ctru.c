/* libctru's calls (3ds.h) over libnx. */
#include <switch.h>

#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>

#define __SWITCH_H_INCLUDED_FOR_SLEEP
#include "3ds.h"

/* The names above are macros now; libnx's are needed below. */
#undef Thread
#undef ThreadFunc
#undef threadCreate
#undef threadJoin
#undef threadFree
#undef svcGetThreadPriority
#undef aptMainLoop
#undef socInit
#undef socExit

/* --- Threads ------------------------------------------------------------ */

struct ctru_thread {
	Thread nx;
	ctru_ThreadFunc entry;
	void *arg;
};

static void trampoline(void *arg)
{
	struct ctru_thread *t = arg;
	t->entry(t->arg);
}

/* libctru's 0x30 is libnx's 0x2C. */
static int map_priority(int prio)
{
	int nx = prio - 4;
	return nx < 0x20 ? 0x20 : nx > 0x3B ? 0x3B : nx;
}

ctru_Thread ctru_threadCreate(ctru_ThreadFunc entry, void *arg,
                              size_t stack_size, int prio, int core_id,
                              bool detached)
{
	(void)core_id;
	(void)detached;
	struct ctru_thread *t = calloc(1, sizeof(*t));
	if (!t)
		return NULL;
	t->entry = entry;
	t->arg = arg;
	/* TLS handshakes and decoders need more room here than on the 3DS:
	 * 64-bit frames. */
	size_t size = (stack_size * 2 + 0xFFF) & ~(size_t)0xFFF;
	if (R_FAILED(threadCreate(&t->nx, trampoline, t, NULL, size,
	                          map_priority(prio), -2))) {
		free(t);
		return NULL;
	}
	if (R_FAILED(threadStart(&t->nx))) {
		threadClose(&t->nx);
		free(t);
		return NULL;
	}
	return t;
}

Result ctru_threadJoin(ctru_Thread t, u64 timeout_ns)
{
	if (timeout_ns == UINT64_MAX)
		return threadWaitForExit(&t->nx);
	return waitSingle(waiterForThread(&t->nx), timeout_ns);
}

void ctru_threadFree(ctru_Thread t)
{
	if (!t)
		return;
	threadClose(&t->nx);
	free(t);
}

Result ctru_svcGetThreadPriority(s32 *out, Handle handle)
{
	(void)handle;
	s32 prio = 0x2C;
	Result rc = svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	*out = prio + 4;
	return rc;
}

/* --- Locks and events --------------------------------------------------- */

void LightLock_Init(LightLock *lock) { mutexInit(lock); }
void LightLock_Lock(LightLock *lock) { mutexLock(lock); }
int LightLock_TryLock(LightLock *lock) { return mutexTryLock(lock) ? 0 : 1; }
void LightLock_Unlock(LightLock *lock) { mutexUnlock(lock); }

void LightEvent_Init(LightEvent *e, ResetType type)
{
	mutexInit(&e->mutex);
	condvarInit(&e->cond);
	e->signaled = 0;
	e->sticky = type == RESET_STICKY;
}

void LightEvent_Signal(LightEvent *e)
{
	mutexLock(&e->mutex);
	e->signaled = 1;
	condvarWakeAll(&e->cond);
	mutexUnlock(&e->mutex);
}

void LightEvent_Clear(LightEvent *e)
{
	mutexLock(&e->mutex);
	e->signaled = 0;
	mutexUnlock(&e->mutex);
}

void LightEvent_Wait(LightEvent *e)
{
	mutexLock(&e->mutex);
	while (!e->signaled)
		condvarWait(&e->cond, &e->mutex);
	if (!e->sticky)
		e->signaled = 0;
	mutexUnlock(&e->mutex);
}

int LightEvent_WaitTimeout(LightEvent *e, s64 timeout_ns)
{
	mutexLock(&e->mutex);
	if (!e->signaled)
		condvarWaitTimeout(&e->cond, &e->mutex, (u64)timeout_ns);
	int got = e->signaled;
	if (got && !e->sticky)
		e->signaled = 0;
	mutexUnlock(&e->mutex);
	return got ? 0 : 1;
}

/* --- Time --------------------------------------------------------------- */

u64 osGetTime(void)
{
	return armTicksToNs(armGetSystemTick()) / 1000000ULL;
}

void osTickCounterStart(TickCounter *t)
{
	t->start = armGetSystemTick();
	t->elapsed = 0;
}

void osTickCounterUpdate(TickCounter *t)
{
	u64 now = armGetSystemTick();
	t->elapsed = now - t->start;
	t->start = now;
}

double osTickCounterRead(const TickCounter *t)
{
	return (double)armTicksToNs(t->elapsed) / 1000000.0;
}

/* --- Randomness and identity -------------------------------------------- */

Result psInit(void) { return 0; }
void psExit(void) {}

Result PS_GenerateRandomBytes(void *out, size_t len)
{
	/* csrng, the console's own generator. */
	Result rc = csrngInitialize();
	if (R_FAILED(rc))
		return rc;
	rc = csrngGetRandomBytes(out, len);
	csrngExit();
	return rc;
}

static Result device_id64(u64 *out)
{
	Result rc = splInitialize();
	if (R_FAILED(rc))
		return rc;
	rc = splGetConfig(SplConfigItem_DeviceId, out);
	splExit();
	return rc;
}

Result PS_GetDeviceId(u32 *device_id)
{
	u64 id = 0;
	Result rc = device_id64(&id);
	*device_id = (u32)(id >> 32);
	return rc;
}

Result PS_GetLocalFriendCodeSeed(u64 *seed)
{
	return device_id64(seed);
}

/* --- SD card ------------------------------------------------------------ */

Result FSUSER_GetArchiveResource(FS_ArchiveResource *out, int media)
{
	(void)media;
	struct statvfs st;
	if (statvfs("sdmc:/", &st) != 0 || !st.f_frsize)
		return 1;
	/* Clusters of 32 KB keep the counts inside 32 bits. */
	u64 cluster = 32768;
	out->sectorSize = 512;
	out->clusterSize = (u32)cluster;
	out->totalClusters = (u32)((u64)st.f_blocks * st.f_frsize / cluster);
	out->freeClusters = (u32)((u64)st.f_bavail * st.f_frsize / cluster);
	return 0;
}

/* --- System ------------------------------------------------------------- */

static bool woke, restored = true;
static AppletHookCookie hook_cookie;
static bool hooked;

static void on_applet(AppletHookType type, void *param)
{
	(void)param;
	if (type == AppletHookType_OnResume) {
		woke = true;
		restored = true;
	}
	if (type == AppletHookType_OnFocusState &&
	    appletGetFocusState() == AppletFocusState_InFocus)
		restored = true;
}

bool ctru_aptMainLoop(void)
{
	if (!hooked) {
		appletHook(&hook_cookie, on_applet, NULL);
		hooked = true;
	}
	return appletMainLoop();
}

bool nx_take_woke(void)
{
	bool was = woke;
	woke = false;
	return was;
}

bool nx_take_restored(void)
{
	bool was = restored;
	restored = false;
	return was;
}

static bool sleep_allowed = true;
static bool media_on;

static void apply_sleep(void)
{
	bool hold = media_on || !sleep_allowed;
	appletSetMediaPlaybackState(hold);
}

void aptSetSleepAllowed(bool allowed)
{
	sleep_allowed = allowed;
	apply_sleep();
}

bool aptIsSleepAllowed(void) { return sleep_allowed; }

void nx_media_playing(bool playing)
{
	if (playing == media_on)
		return;
	media_on = playing;
	apply_sleep();
}

void osSetSpeedupEnable(bool on) { (void)on; }

bool osIsHeadsetConnected(void)
{
	static int ready = -1;
	if (ready < 0)
		/* Not asked outside Atmosphere, as on an emulator: Ryujinx
		 * does not implement audctl and stops the app. */
		ready = hosversionIsAtmosphere() &&
		        R_SUCCEEDED(audctlInitialize());
	if (!ready)
		return false;
	AudioTarget target = AudioTarget_Invalid;
	if (R_FAILED(audctlGetActiveOutputTarget(&target)) &&
	    R_FAILED(audctlGetDefaultTarget(&target)))
		return false;
	return target == AudioTarget_Headphone;
}

static bool nifm_ready(void)
{
	static int ready = -1;
	if (ready < 0)
		ready = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
	return ready == 1;
}

static bool wifi_info(u32 *bars, bool *connected)
{
	NifmInternetConnectionType type;
	NifmInternetConnectionStatus status;
	u32 strength = 0;
	if (!nifm_ready())
		return false;
	Result rc = nifmGetInternetConnectionStatus(&type, &strength, &status);
	*bars = R_SUCCEEDED(rc) ? strength : 0;
	*connected = R_SUCCEEDED(rc) &&
	             status == NifmInternetConnectionStatus_Connected;
	return true;
}

u8 osGetWifiStrength(void)
{
	u32 bars = 0;
	bool connected = false;
	wifi_info(&bars, &connected);
	return (u8)(bars > 3 ? 3 : bars);
}

Result acInit(void) { return nifm_ready() ? 0 : 1; }
void acExit(void) {}

Result ACU_GetWifiStatus(u32 *out)
{
	u32 bars;
	bool connected;
	if (!wifi_info(&bars, &connected))
		return 1;
	*out = connected ? 1 : 0;
	return 0;
}

Result ACU_GetStatus(u32 *out)
{
	u32 bars;
	bool connected;
	if (!wifi_info(&bars, &connected))
		return 1;
	*out = connected ? 3 : 1;
	return 0;
}

Result cfguInit(void) { return setInitialize(); }
void cfguExit(void) { setExit(); }

Result CFGU_GetSystemLanguage(u8 *out)
{
	u64 code = 0;
	SetLanguage lang;
	Result rc = setGetSystemLanguage(&code);
	if (R_SUCCEEDED(rc))
		rc = setMakeLanguage(code, &lang);
	if (R_FAILED(rc))
		return rc;
	*out = lang == SetLanguage_ES || lang == SetLanguage_ES419
	       ? CFG_LANGUAGE_ES : CFG_LANGUAGE_EN;
	return 0;
}

Result ctru_socInit(u32 *buffer, u32 size)
{
	(void)buffer;
	(void)size;
	/* The default has 3 BSD sessions; the app's threads (player, loader,
	 * covers, downloads, the dealer's socket) each block in one at a time. */
	SocketInitConfig cfg = *socketGetDefaultInitConfig();
	cfg.num_bsd_sessions = 10;
	cfg.sb_efficiency = 8;
	return socketInitialize(&cfg);
}

Result ctru_socExit(void)
{
	socketExit();
	return 0;
}

bool nx_keyboard(const char *hint, char *out, size_t size)
{
	SwkbdConfig kbd;
	if (R_FAILED(swkbdCreate(&kbd, 0)))
		return false;
	swkbdConfigMakePresetDefault(&kbd);
	swkbdConfigSetGuideText(&kbd, hint);
	swkbdConfigSetStringLenMax(&kbd, (u32)(size - 1));
	out[0] = '\0';
	Result rc = swkbdShow(&kbd, out, size);
	swkbdClose(&kbd);
	restored = true;
	return R_SUCCEEDED(rc) && out[strspn(out, " ")] != '\0';
}

bool nx_battery(int *percent, bool *charging)
{
	static int ready = -1;
	if (ready < 0)
		ready = R_SUCCEEDED(psmInitialize());
	if (!ready)
		return false;
	u32 charge = 0;
	PsmChargerType charger = PsmChargerType_Unconnected;
	if (R_FAILED(psmGetBatteryChargePercentage(&charge)))
		return false;
	psmGetChargerType(&charger);
	*percent = (int)charge;
	*charging = charger != PsmChargerType_Unconnected;
	return true;
}

/* --- Input -------------------------------------------------------------- */

/* The panel column's left edge, in units (theme.h, FICHA/PANEL). */
#define PANEL_ORIGIN_X 288

static PadState pad;
static bool pad_ready;
static u32 down, held, up, repeated;
static touchPosition touch_at;
static bool touch_mode;
static u32 repeat_delay = 18, repeat_interval = 6, repeat_frames;

#define HINT_MAX 12
static struct { s16 x, y, w, h; u32 key; } hint_area[HINT_MAX];
static int hint_count;
/* The key the finger down holds, 0 when it began elsewhere. */
static u32 hint_key;
static bool finger_down;

void nx_hint_clear(void)
{
	hint_count = 0;
}

void nx_hint_add(int x, int y, int w, int h, u32 key)
{
	if (key && hint_count < HINT_MAX) {
		hint_area[hint_count].x = (s16)x;
		hint_area[hint_count].y = (s16)y;
		hint_area[hint_count].w = (s16)w;
		hint_area[hint_count].h = (s16)h;
		hint_area[hint_count++].key = key;
	}
}

static u32 hint_at(int x, int y)
{
	for (int i = 0; i < hint_count; i++)
		if (x >= hint_area[i].x && x < hint_area[i].x + hint_area[i].w &&
		    y >= hint_area[i].y && y < hint_area[i].y + hint_area[i].h)
			return hint_area[i].key;
	return 0;
}

static u32 map_buttons(u64 k)
{
	static const struct { u64 nx; u32 ctru; } map[] = {
		{ HidNpadButton_A, KEY_A }, { HidNpadButton_B, KEY_B },
		{ HidNpadButton_X, KEY_X }, { HidNpadButton_Y, KEY_Y },
		{ HidNpadButton_L, KEY_L }, { HidNpadButton_R, KEY_R },
		{ HidNpadButton_ZL, KEY_ZL }, { HidNpadButton_ZR, KEY_ZR },
		{ HidNpadButton_Plus, KEY_START },
		{ HidNpadButton_Minus, KEY_SELECT },
		{ HidNpadButton_StickR, KEY_RSTICK },
		{ HidNpadButton_Left, KEY_DLEFT },
		{ HidNpadButton_Right, KEY_DRIGHT },
		{ HidNpadButton_Up, KEY_DUP }, { HidNpadButton_Down, KEY_DDOWN },
		{ HidNpadButton_StickLLeft, KEY_CPAD_LEFT },
		{ HidNpadButton_StickLRight, KEY_CPAD_RIGHT },
		{ HidNpadButton_StickLUp, KEY_CPAD_UP },
		{ HidNpadButton_StickLDown, KEY_CPAD_DOWN },
		{ HidNpadButton_StickRLeft, KEY_CSTICK_LEFT },
		{ HidNpadButton_StickRRight, KEY_CSTICK_RIGHT },
		{ HidNpadButton_StickRUp, KEY_CSTICK_UP },
		{ HidNpadButton_StickRDown, KEY_CSTICK_DOWN },
	};
	u32 out = 0;
	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
		if (k & map[i].nx)
			out |= map[i].ctru;
	return out;
}

void hidScanInput(void)
{
	if (!pad_ready) {
		padConfigureInput(1, HidNpadStyleSet_NpadStandard);
		padInitializeDefault(&pad);
		hidInitializeTouchScreen();
		pad_ready = true;
	}
	padUpdate(&pad);
	u32 now = map_buttons(padGetButtons(&pad));
	HidTouchScreenState state = {0};
	if (hidGetTouchScreenStates(&state, 1) && state.count > 0) {
		/* 1280x720 touch panel over a 640x360 canvas in units. */
		int x = (int)state.touches[0].x / 2;
		int y = (int)state.touches[0].y / 2;
		if (!finger_down)
			hint_key = hint_at(x, y);
		finger_down = true;
		if (hint_key) {
			now |= hint_key;
		} else {
			now |= KEY_TOUCH;
			touch_at.px = (s16)(x - PANEL_ORIGIN_X);
			touch_at.py = (s16)y;
		}
		touch_mode = true;
	} else {
		finger_down = false;
		if (now)
			touch_mode = false;
	}
	down = now & ~held;
	up = held & ~now;
	repeated = down;
	if (now && now == held) {
		if (++repeat_frames >= repeat_delay) {
			repeated = now;
			repeat_frames = repeat_delay > repeat_interval
			                ? repeat_delay - repeat_interval : 0;
		}
	} else {
		repeat_frames = 0;
	}
	held = now;
}

u32 hidKeysDown(void) { return down; }
u32 hidKeysHeld(void) { return held; }
u32 hidKeysUp(void) { return up; }
u32 hidKeysDownRepeat(void) { return repeated; }
void hidSetRepeatParameters(u32 delay, u32 interval)
{
	repeat_delay = delay;
	repeat_interval = interval;
}
void hidTouchRead(touchPosition *pos) { *pos = touch_at; }
bool nx_touch_mode(void) { return touch_mode; }
