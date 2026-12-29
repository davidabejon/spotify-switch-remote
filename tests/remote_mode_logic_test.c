/* Host tests of source/ui/remote_mode_logic.h. From the repository root:
 *
 *   gcc -std=gnu11 -Wall -Wextra -Isource/ui \
 *       tests/remote_mode_logic_test.c -o remote_mode_test
 */
#include "remote_mode_logic.h"

#include <assert.h>

static void test_context(void)
{
	char out[64];
	assert(remote_context_for("spotify:album:a", "u", out, sizeof(out)));
	assert(strcmp(out, "spotify:album:a") == 0);
	assert(remote_context_for(REMOTE_LIKED_URI, "u", out, sizeof(out)));
	assert(strcmp(out, "spotify:user:u:collection") == 0);
	assert(!remote_context_for(REMOTE_LIKED_URI, "", out, sizeof(out)));
	assert(!remote_context_for("spotify:track:t", "u", out, sizeof(out)));
	assert(!remote_context_for(NULL, "u", out, sizeof(out)));
	assert(!remote_context_for("spotify:playlist:p", "u", out, 8));
	assert(!out[0]);

	remote_play_context("spotify:playlist:p", "u", "spotify:album:a",
	                    "spotify:track:t", out, sizeof(out));
	assert(strcmp(out, "spotify:playlist:p") == 0);
	remote_play_context("", "u", "spotify:album:a", "spotify:track:t", out,
	                    sizeof(out));
	assert(strcmp(out, "spotify:album:a") == 0);
	remote_play_context(NULL, "u", "", "spotify:track:t", out, sizeof(out));
	assert(strcmp(out, "spotify:track:t") == 0);
}

static void test_volume(void)
{
	assert(remote_volume_step(50, 1) == 55);
	assert(remote_volume_step(50, -1) == 45);
	assert(remote_volume_step(52, 1) == 55);
	assert(remote_volume_step(52, -1) == 50);
	assert(remote_volume_step(100, 1) == 100);
	assert(remote_volume_step(0, -1) == 0);
	assert(remote_volume_step(3, -1) == 0);
}

static void test_devices(void)
{
	assert(DEVICES_VISIBLE >= 3);
	assert(devices_first(0, 0, 2) == 0);
	assert(devices_first(0, DEVICES_VISIBLE, 17) == 1);
	assert(devices_first(5, 2, 17) == 2);
	assert(devices_first(14, -1, 3) == 0);
	ui_rect last = devices_row_rect(DEVICES_VISIBLE - 1);
	assert(last.y + last.h <= FICHA_BOTTOM);
	ui_rect r = devices_row_rect(0);
	assert(devices_hit(r.x, r.y, 2, 5) == 2);
	assert(devices_hit(r.x, r.y - 1, 0, 5) == -1);
	assert(devices_hit(r.x, devices_row_rect(1).y, 0, 1) == -1);
}

int main(void)
{
	test_context();
	test_volume();
	test_devices();
	puts("remote_mode_logic: ok");
	return 0;
}
