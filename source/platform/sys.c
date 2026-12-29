#include "sys.h"

#include <3ds.h>

#include <time.h>

long long sys3ds_clock(void)
{
	time_t now = time(NULL);
	return now == (time_t)-1 ? -1 : (long long)now;
}

bool sys3ds_battery(int *level, bool *adapter)
{
	int pct = 0;
	bool charging = false;
	if (!nx_battery(&pct, &charging))
		return false;
	/* Five steps, as the status bar draws them. */
	*level = (pct + 19) / 20;
	if (*level > 5)
		*level = 5;
	*adapter = charging;
	return true;
}

bool sys3ds_battery_pct_init(void)
{
	int pct = 0;
	bool charging = false;
	return nx_battery(&pct, &charging);
}

void sys3ds_battery_pct_exit(void)
{
}

int sys3ds_wifi_bars(void)
{
	u8 bars = osGetWifiStrength();
	return bars > 3 ? 3 : bars;
}

int sys3ds_battery_pct(void)
{
	int pct = 0;
	bool charging = false;
	if (!nx_battery(&pct, &charging))
		return -1;
	return pct > 100 ? 100 : pct;
}
