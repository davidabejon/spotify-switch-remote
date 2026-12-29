/* Host tests of the remote control's pure logic (source/ui/remote_logic.h).
 * Every name and id here is made up. From the repository root:
 *
 *   gcc -std=gnu11 -Wall -Wextra -Isource/ui -Isource/platform \
 *       tests/remote_logic_test.c source/platform/json.c -o remote_test
 */
#include "remote_logic.h"

#include <assert.h>

static void test_json_pairs(void)
{
	const char *o = " {\"a\":{\"b\":[1,\"}\"]}, \"k\\\"2\" : 3 } ";
	size_t cur = 0, kl, vl;
	const char *k, *v;
	char key[8];
	assert(json_complete(o, strlen(o)));
	assert(json_pair_next(o, strlen(o), &cur, &k, &kl, &v, &vl));
	assert(json_slice_str(k, kl, key, sizeof(key)) && strcmp(key, "a") == 0);
	assert(vl == strlen("{\"b\":[1,\"}\"]}"));
	assert(json_pair_next(o, strlen(o), &cur, &k, &kl, &v, &vl));
	assert(json_slice_str(k, kl, key, sizeof(key)));
	assert(strcmp(key, "k\"2") == 0 && vl == 1 && *v == '3');
	assert(!json_pair_next(o, strlen(o), &cur, &k, &kl, &v, &vl));
	cur = 0;
	assert(!json_pair_next("{}", 2, &cur, &k, &kl, &v, &vl));
	assert(!json_complete("{\"a\":[1", 7));
}

/* A made-up cluster, shaped like the service's. */
static const char REMOTE_CLUSTER[] =
	"{\"timestamp\":\"1000000000500\","
	"\"player_state\":{\"timestamp\":\"1000000000000\","
	"\"context_uri\":\"spotify:playlist:ctx\","
	"\"track\":{\"uri\":\"spotify:track:one\",\"uid\":\"u1\","
	"\"metadata\":{\"duration\":\"200000\",\"media.type\":\"audio\"}},"
	"\"playback_speed\":1.0,\"position_as_of_timestamp\":\"5000\","
	"\"duration\":\"200000\",\"is_playing\":true,\"is_paused\":false,"
	"\"options\":{\"shuffling_context\":true,\"repeating_context\":true,"
	"\"repeating_track\":false,\"modes\":{\"jam\":\"off\"}},"
	"\"next_tracks\":["
	"{\"uri\":\"spotify:track:two\",\"provider\":\"queue\"},"
	"{\"uri\":\"spotify:delimiter\"},"
	"{\"uri\":\"spotify:track:three\",\"provider\":\"context\","
	"\"metadata\":{\"title\":\"not the current one\"}}]},"
	"\"devices\":{"
	"\"aaaa\":{\"can_play\":true,\"volume\":32768,"
	"\"name\":\"Test \\\"box\\\"\",\"device_type\":\"COMPUTER\","
	"\"capabilities\":{\"is_controllable\":true,\"disable_volume\":true}},"
	"\"hobs_self\":{\"name\":\"me\",\"capabilities\":{\"hidden\":true}},"
	"\"bbbb\":{\"name\":\"Phone\",\"device_type\":\"SMARTPHONE\"}},"
	"\"active_device_id\":\"aaaa\","
	"\"server_timestamp_ms\":\"1000000002000\"}";

static void test_remote_cluster(void)
{
	static remote_cluster c, u;
	size_t len = strlen(REMOTE_CLUSTER);
	assert(remote_parse_cluster(REMOTE_CLUSTER, len, 700, &c));
	assert(c.device_count == 2 && c.active == 0);
	assert(strcmp(c.active_id, "aaaa") == 0);
	const remote_device *d = &c.devices[0];
	assert(strcmp(d->id, "aaaa") == 0 && strcmp(d->name, "Test \"box\"") == 0);
	assert(strcmp(d->type, "COMPUTER") == 0 && d->volume == 32768);
	assert(d->active && d->can_play && d->controllable && d->volume_disabled);
	d = &c.devices[1];
	assert(strcmp(d->id, "bbbb") == 0 && d->volume == 0);
	assert(!d->active && !d->can_play && !d->controllable);

	assert(c.has_player && remote_is_playing(&c) && c.shuffle);
	assert(c.repeat == REMOTE_REPEAT_CONTEXT);
	assert(strcmp(c.track.uri, "spotify:track:one") == 0);
	assert(!c.track.title[0] && !c.track.artist[0]);
	assert(strcmp(c.context_uri, "spotify:playlist:ctx") == 0);
	assert(c.next_count == 2 && c.next[0].queued && !c.next[1].queued);
	assert(strcmp(c.next[1].uri, "spotify:track:three") == 0);
	assert(c.changed_ms == 1000000000500LL && c.duration_ms == 200000);

	/* 5 s, plus 2 s on the server, plus what passed here since. */
	assert(remote_position_ms(&c, 700) == 7000);
	assert(remote_position_ms(&c, 1700) == 8000);
	assert(remote_position_ms(&c, 999999999) == 200000);
	c.paused = true;
	assert(remote_position_ms(&c, 1700) == 5000);
	c.paused = false;
	c.speed = 0;
	assert(remote_position_ms(&c, 1700) == 5000);
	c.speed = 1.5;
	assert(remote_position_ms(&c, 700) == 8000);

	/* The pushed wrapper reads the same. */
	static char wrapped[sizeof(REMOTE_CLUSTER) + 128];
	int n = snprintf(wrapped, sizeof(wrapped),
	                 "{\"cluster\":%s,\"update_reason\":\"X\","
	                 "\"devices_that_changed\":[\"bbbb\"]}", REMOTE_CLUSTER);
	assert(remote_parse_cluster(wrapped, (size_t)n, 700, &u));
	assert(u.device_count == 2 && u.next_count == 2);
	assert(remote_position_ms(&u, 700) == 7000);

	/* Cut short, or something else: nothing is read. */
	for (size_t cut = 0; cut < len; cut += 37)
		assert(!remote_parse_cluster(REMOTE_CLUSTER, cut, 0, &u));
	assert(!remote_parse_cluster("{\"error\":1}", 11, 0, &u));
	assert(u.active == -1 && u.device_count == 0);

	const char *bare =
		"{\"player_state\":{\"is_playing\":true,"
		"\"position_as_of_timestamp\":\"10\",\"track\":{"
		"\"uri\":\"spotify:track:x\",\"album_uri\":\"spotify:album:top\","
		"\"metadata\":{\"title\":\"T\",\"artist_name\":\"A\","
		"\"album_title\":\"L\",\"artist_uri\":\"spotify:artist:m\","
		"\"duration\":\"900\"}}}}";
	assert(remote_parse_cluster(bare, strlen(bare), 0, &u));
	assert(u.speed == 1.0 && u.duration_ms == 900 && u.active == -1);
	assert(strcmp(u.track.title, "T") == 0 && strcmp(u.track.album, "L") == 0);
	assert(strcmp(u.track.artist, "A") == 0);
	assert(strcmp(u.track.album_uri, "spotify:album:top") == 0);
	assert(strcmp(u.track.artist_uri, "spotify:artist:m") == 0);
	assert(remote_position_ms(&u, 100) == 110);
}

static void test_remote_large_cluster(void)
{
	/* Past 100 KB, more devices than fit and the active one last. */
	static char big[200 * 1024];
	static remote_cluster c;
	size_t n = (size_t)snprintf(big, sizeof(big),
	                            "{\"active_device_id\":\"d39\",\"devices\":{");
	for (int i = 0; i < 40; i++) {
		n += (size_t)snprintf(big + n, sizeof(big) - n,
		                      "%s\"d%d\":{\"name\":\"", i ? "," : "", i);
		for (int j = 0; j < 100; j++)
			n += (size_t)snprintf(big + n, sizeof(big) - n, "\xc3\xa9");
		n += (size_t)snprintf(big + n, sizeof(big) - n, "\"}");
	}
	n += (size_t)snprintf(big + n, sizeof(big) - n,
	                      "},\"player_state\":{\"next_tracks\":[");
	for (int i = 0; i < 1500; i++)
		n += (size_t)snprintf(big + n, sizeof(big) - n,
		                      "%s{\"uri\":\"spotify:track:%d\",\"uid\":"
		                      "\"0123456789012345678901234567890123456789\"}",
		                      i ? "," : "", i);
	n += (size_t)snprintf(big + n, sizeof(big) - n, "]}}");
	assert(n > 100 * 1024 && n < sizeof(big));
	assert(remote_parse_cluster(big, n, 0, &c));
	assert(c.device_count == REMOTE_DEVICES_MAX);
	assert(c.active == REMOTE_DEVICES_MAX - 1);
	assert(strcmp(c.devices[c.active].id, "d39") == 0);
	/* Cut between characters: an even number of bytes. */
	assert(strlen(c.devices[0].name) == REMOTE_TEXT_MAX - 2);
	assert(c.next_count == REMOTE_NEXT_MAX);
}

static void remote_expect(const remote_request *r, const char *method,
                          const char *kind, const char *body)
{
	char path[256];
	snprintf(path, sizeof(path), "/connect-state/v1/%s/from/me/to/you", kind);
	assert(strcmp(r->method, method) == 0);
	assert(strcmp(r->path, path) == 0);
	assert(strcmp(r->body, body) == 0);
}

static void test_remote_commands(void)
{
	remote_request r;
	const char *cmd = "player/command";
	assert(remote_cmd_pause(&r, "me", "you"));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":\"pause\"}}");
	assert(remote_cmd_resume(&r, "me", "you"));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":\"resume\"}}");
	assert(remote_cmd_next(&r, "me", "you"));
	remote_expect(&r, "POST", cmd,
	              "{\"command\":{\"endpoint\":\"skip_next\"}}");
	assert(remote_cmd_prev(&r, "me", "you"));
	remote_expect(&r, "POST", cmd,
	              "{\"command\":{\"endpoint\":\"skip_prev\"}}");
	assert(remote_cmd_seek(&r, "me", "you", 61000));
	remote_expect(&r, "POST", cmd,
	              "{\"command\":{\"endpoint\":\"seek_to\",\"value\":61000}}");
	assert(remote_cmd_shuffle(&r, "me", "you", true));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":"
	              "\"set_shuffling_context\",\"value\":true}}");
	assert(remote_cmd_repeat(&r, "me", "you", REMOTE_REPEAT_TRACK));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":"
	              "\"set_options\",\"repeating_context\":false,"
	              "\"repeating_track\":true}}");
	assert(remote_cmd_add_to_queue(&r, "me", "you", "a\"b\\c\n"));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":"
	              "\"add_to_queue\",\"track\":{\"uri\":\"a\\\"b\\\\c\\u000a\","
	              "\"provider\":\"queue\","
	              "\"metadata\":{\"is_queued\":\"true\"}}}}");
	assert(remote_cmd_play(&r, "me", "you", "spotify:album:a",
	                       "spotify:track:t"));
	remote_expect(&r, "POST", cmd, "{\"command\":{\"endpoint\":\"play\","
	              "\"context\":{\"uri\":\"spotify:album:a\","
	              "\"url\":\"context://spotify:album:a\",\"metadata\":{}},"
	              "\"play_origin\":{\"feature_identifier\":\"harmony\"},"
	              "\"options\":{\"license\":\"tft\","
	              "\"skip_to\":{\"track_uri\":\"spotify:track:t\"},"
	              "\"player_options_override\":{}}}}");
	assert(json_complete(r.body, strlen(r.body)));
	assert(remote_cmd_play(&r, "me", "you", "spotify:album:a", NULL));
	assert(strstr(r.body, "\"skip_to\":{},"));
	assert(remote_cmd_transfer(&r, "me", "you"));
	remote_expect(&r, "POST", "connect/transfer",
	              "{\"transfer_options\":{\"restore_paused\":\"restore\"}}");
	assert(remote_cmd_volume(&r, "me", "you", remote_volume_value(40)));
	remote_expect(&r, "PUT", "connect/volume", "{\"volume\":26214}");
	assert(remote_volume_percent(26214) == 40);
	assert(remote_volume_value(150) == REMOTE_VOLUME_MAX);

	assert(remote_cmd_pause(&r, "a/b", "c d"));
	assert(strcmp(r.path,
	              "/connect-state/v1/player/command/from/a%2Fb/to/c%20d") == 0);
	assert(!remote_cmd_pause(&r, "me", ""));
	assert(!remote_cmd_play(&r, "me", "you", "", NULL));
	assert(!remote_cmd_add_to_queue(&r, "me", "you", NULL));
	static char huge[2000];
	memset(huge, 'x', sizeof(huge) - 1);
	assert(!remote_cmd_add_to_queue(&r, "me", "you", huge));
	assert(!remote_cmd_pause(&r, "me", huge));
}

int main(void)
{
	test_json_pairs();
	test_remote_cluster();
	test_remote_large_cluster();
	test_remote_commands();
	puts("remote logic: ok");
	return 0;
}
