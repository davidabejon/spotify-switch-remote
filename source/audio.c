/* libnx first: 3ds.h renames what both libraries have (compat/3ds.h). */
#include <switch.h>

#include "audio.h"

#include "app.h"
#include "audio_queue_logic.h"
#include "resume_logic.h"
#include "stb_vorbis.h"

#include <3ds.h>

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

/* 8 x 2048 frames is ~370 ms of audio at 44.1 kHz: enough cushion to ride
 * out the moments the decoder or the card keeps the thread away. */
#define WAVE_BUFFERS 8
#define FRAMES_PER_BUFFER 2048
#define INPUT_CAPACITY (128 * 1024)
/* The thread runs above the interface. With this many buffers queued it
 * rests between them, so filling the rest (at a track's start, after a
 * seek) does not freeze the screens. */
#define COMFORT_BUFFERS 4
/* How long it sleeps with nothing to do, unless a command wakes it. */
#define IDLE_WAIT_NS (4 * 1000 * 1000LL)
/* stb_vorbis takes its scratch from the stack. */
#define AUDIO_STACK (64 * 1024)
#define BUFFER_BYTES (FRAMES_PER_BUFFER * 4)
/* The audren memory pool: every wave buffer, page sized. */
#define POOL_BYTES \
	(((size_t)BUFFER_BYTES * WAVE_BUFFERS + AUDREN_MEMPOOL_ALIGNMENT - 1) & \
	 ~(size_t)(AUDREN_MEMPOOL_ALIGNMENT - 1))
/* The one voice the app plays. */
#define VOICE 0

/* Everything one track holds; zeroed between tracks. The thread's while
 * `active`, the main thread's the rest of the time: AUDIO_CMD_START hands
 * it over and audio_unload takes it back. */
typedef struct {
	audio_params p;
	AudioDriverWaveBuf waves[WAVE_BUFFERS];
	bool wave_submitted[WAVE_BUFFERS];
	uint8_t *input;
	stb_vorbis *decoder;
	bool decoder_open;
	bool eof;
	bool final_wave_submitted;
	size_t input_len;
	size_t source_pos;
	size_t pcm_frames;
	size_t total_audio_frames;
	size_t completed_audio_frames;
	size_t displayed_played_frames;
	int16_t pcm[FRAMES_PER_BUFFER * 2];
	float **decoded;
	int decoded_samples;
	int decoded_offset;
	stb_vorbis_info info;
	/* After a seek: the clock shows `seek_frame`, the sample asked for,
	 * until the decoder finds a page and knows where it really is; the
	 * frames it decoded since the seek, to work that out; the byte the
	 * decoder was sent to, and whether that was already corrected once. */
	bool seek_sync;
	long long seek_frame;
	long long seek_decoded;
	size_t seek_byte;
	bool seek_refined;
	audio_end end;
	str_id error;
	int error_code;
} audio_track;

static audio_track track;
static bool active;           /* the thread's: it has a track */
static bool loaded;           /* the main thread's: a track was handed over */
static bool loop_sent;

static Thread thread;
static LightEvent wake;
static LightEvent stopped;    /* the thread let go of the track */
static LightLock lock;        /* around the queue and the status */
static audio_queue commands;
static audio_status status;

/* The renderer, set up once. The driver is not thread safe: every call
 * into it, and the voice's wanted state, is under drv_lock. Only the audio
 * thread makes and drops the voice. */
static const AudioRendererConfig renderer_config = {
	.output_rate = AudioRendererOutputRate_48kHz,
	.num_voices = 4,
	.num_effects = 0,
	.num_sinks = 1,
	.num_mix_objs = 1,
	.num_mix_buffers = 2,
};
static AudioDriver drv;
static LightLock drv_lock;
static bool audren_up;
static uint8_t *pool;
static bool voice_ready;
static bool want_paused;
static float want_volume = 1.0f;
/* Mono sound: both speakers play the same mix (Settings). */
static bool sound_mono;
/* Frames of the buffers the voice has finished since it was made, which
 * its own sample count includes. */
static size_t voice_done_frames;
static u64 updated_at;

/* --- The voice. drv_lock held. ----------------------------------------- */

static void apply_mix(void)
{
	float same = sound_mono ? 0.5f : 1.0f;
	float cross = sound_mono ? 0.5f : 0.0f;
	audrvVoiceSetMixFactor(&drv, VOICE, same, 0, 0);
	audrvVoiceSetMixFactor(&drv, VOICE, cross, 0, 1);
	audrvVoiceSetMixFactor(&drv, VOICE, cross, 1, 0);
	audrvVoiceSetMixFactor(&drv, VOICE, same, 1, 1);
}

static bool make_voice(int sample_rate)
{
	LightLock_Lock(&drv_lock);
	if (!voice_ready &&
	    audrvVoiceInit(&drv, VOICE, 2, PcmFormat_Int16, sample_rate)) {
		audrvVoiceSetDestinationMix(&drv, VOICE, AUDREN_FINAL_MIX_ID);
		apply_mix();
		audrvVoiceSetVolume(&drv, VOICE, want_volume);
		audrvVoiceStart(&drv, VOICE);
		audrvVoiceSetPaused(&drv, VOICE, want_paused);
		voice_done_frames = 0;
		voice_ready = true;
	}
	bool ready = voice_ready;
	LightLock_Unlock(&drv_lock);
	return ready;
}

/* Sends what changed to the renderer and reads back the buffers' states. */
static void update_driver(void)
{
	LightLock_Lock(&drv_lock);
	audrvUpdate(&drv);
	updated_at = osGetTime();
	LightLock_Unlock(&drv_lock);
}

/* Fades the voice out, then drops it with whatever it had queued: cutting
 * it in the middle of a wave would click. */
static void drop_voice(void)
{
	if (!voice_ready)
		return;
	LightLock_Lock(&drv_lock);
	voice_ready = false;   /* the main thread leaves it alone now */
	bool sounding = !audrvVoiceIsPaused(&drv, VOICE);
	audrvVoiceSetVolume(&drv, VOICE, 0.0f);
	audrvUpdate(&drv);
	LightLock_Unlock(&drv_lock);
	if (sounding)
		audrenWaitFrame();
	LightLock_Lock(&drv_lock);
	audrvVoiceStop(&drv, VOICE);
	audrvUpdate(&drv);
	LightLock_Unlock(&drv_lock);
	audrenWaitFrame();
	LightLock_Lock(&drv_lock);
	audrvVoiceDrop(&drv, VOICE);
	audrvUpdate(&drv);
	LightLock_Unlock(&drv_lock);
}

static bool wave_busy(int i)
{
	AudioDriverWaveBufState state = track.waves[i].state;
	return state != AudioDriverWaveBufState_Free &&
	       state != AudioDriverWaveBufState_Done;
}

/* --- The thread -------------------------------------------------------- */

typedef enum {
	PUMP_AGAIN,   /* made progress: go on */
	PUMP_SENT,    /* a buffer went to the renderer */
	PUMP_YIELD    /* the queue is full, the download behind, or it ended */
} pump_step;

static pump_step fail_with(str_id id, int code)
{
	track.end = AUDIO_FAILED;
	track.error = id;
	track.error_code = code;
	return PUMP_YIELD;
}

static pump_step fail(str_id id)
{
	return fail_with(id, 0);
}

/* Drops what is queued and decoded, and reads on from byte `at`. */
static void restart_at(size_t at, size_t frame)
{
	drop_voice();
	for (int i = 0; i < WAVE_BUFFERS; i++) {
		track.waves[i].state = AudioDriverWaveBufState_Free;
		track.wave_submitted[i] = false;
	}
	track.decoded = NULL;
	track.decoded_samples = track.decoded_offset = 0;
	track.input_len = 0;
	track.pcm_frames = 0;
	track.eof = false;
	track.final_wave_submitted = false;
	track.source_pos = at;
	track.completed_audio_frames = frame;
	track.displayed_played_frames = frame;
}

/* From the start again. The track is all here already, so it comes from
 * memory, with no key nor download to ask for again; the decoder is closed
 * and pump_once opens a new one at the file's start. */
static void rewind_track(void)
{
	if (track.decoder)
		stb_vorbis_close(track.decoder);
	track.decoder = NULL;
	track.decoder_open = false;
	restart_at(SPOTIFY_OGG_HEADER, 0);
	track.total_audio_frames = 0;
	track.seek_sync = false;
	track.p.resume_ms = 0;
	track.end = AUDIO_PLAYING;
}

/* Sends the decoder to byte `at` and asks the download for what comes
 * there (track_stream_seek). The clock shows `frame` until the decoder
 * finds where it landed. */
static void seek_to_byte(size_t at, long long frame)
{
	/* From here it scans for the next Ogg page, which tells it the
	 * sample it is at. */
	stb_vorbis_flush_pushdata(track.decoder);
	restart_at(at, (size_t)frame);
	track.seek_sync = true;
	track.seek_frame = frame;
	track.seek_decoded = 0;
	track.seek_byte = at;
	track_stream_seek(track.p.stream, at);
}

/* The sample at `ms`. */
static long long frame_at(uint32_t ms)
{
	return (long long)ms * track.info.sample_rate / 1000;
}

/* The byte where sample `frame` should be, as if the bit rate were even:
 * Vorbis is not, so the guess is corrected once the decoder knows where it
 * landed (seek_settle). */
static size_t seek_guess(long long frame)
{
	long long total = frame_at(track.p.duration_ms);
	size_t len = track.p.stream->len;
	size_t body = len - SPOTIFY_OGG_HEADER;
	if (total <= 0 || frame <= 0)
		return SPOTIFY_OGG_HEADER;
	if (frame >= total)
		return len;
	return SPOTIFY_OGG_HEADER +
	       (size_t)((unsigned long long)body * (unsigned long long)frame /
	                (unsigned long long)total);
}

/* A frame of `samples` came out after a seek: once the decoder knows the
 * sample it ends at, the clock follows the real position. Landed more
 * than SEEK_SLACK_S off, it seeks once more, from where it landed, at the
 * file's average rate. */
#define SEEK_SLACK_S 2
static void seek_settle(int samples)
{
	track.seek_decoded += samples;
	int offset = stb_vorbis_get_sample_offset(track.decoder);
	if (offset < 0)
		return;
	track.seek_sync = false;
	long long landed = (long long)offset - track.seek_decoded;
	if (landed < 0)
		landed = 0;
	long long off = landed - track.seek_frame;
	long long slack = (long long)SEEK_SLACK_S * track.info.sample_rate;
	long long total = frame_at(track.p.duration_ms);
	if (!track.seek_refined && total > 0 && (off > slack || off < -slack)) {
		long long len = (long long)track.p.stream->len;
		long long at = (long long)track.seek_byte -
		               off * (len - SPOTIFY_OGG_HEADER) / total;
		if (at < SPOTIFY_OGG_HEADER)
			at = SPOTIFY_OGG_HEADER;
		if (at > len)
			at = len;
		track.seek_refined = true;
		seek_to_byte((size_t)at, track.seek_frame);
		return;
	}
	/* The clock counts from where the audio after the seek starts. */
	long long base = (long long)track.completed_audio_frames + off;
	track.completed_audio_frames = base < 0 ? 0 : (size_t)base;
	track.displayed_played_frames = track.completed_audio_frames;
}

/* Moves to `permille` of the track, paused or not. Only once the whole file
 * is downloaded: seeking into a part still on its way left the track silent
 * on the console. */
static void seek_permille(int permille)
{
	const track_stream *ts = track.p.stream;
	if (track.end != AUDIO_PLAYING || !track.decoder_open || !ts->data ||
	    !ts->dl_done || ts->len <= SPOTIFY_OGG_HEADER || !track.p.duration_ms)
		return;
	if (permille < 0)
		permille = 0;
	if (permille > 1000)
		permille = 1000;
	long long frame = frame_at(track.p.duration_ms) * permille / 1000;
	track.p.resume_ms = 0;
	track.seek_refined = false;
	seek_to_byte(seek_guess(frame), frame);
}

/* Once the download, which runs from the start of the file, is past where
 * the track was left, it moves there: only bytes already in are read. A
 * download that failed before leaves it playing from the start. */
static void resume_tick(void)
{
	const track_stream *ts = track.p.stream;
	if (!track.p.resume_ms || !track.decoder_open || !ts->data ||
	    ts->len <= SPOTIFY_OGG_HEADER || !track.p.duration_ms)
		return;
	bool done = worker_finished(track.p.download);
	long long frame = frame_at(track.p.resume_ms);
	size_t at = seek_guess(frame);
	if (ts->dl_done ||
	    track_stream_available(ts, SPOTIFY_OGG_HEADER) >=
	    resume_needed(at, ts->len)) {
		track.seek_refined = false;
		seek_to_byte(at, frame);
	} else if (!done) {
		return;
	}
	track.p.resume_ms = 0;
}

/* Counts the buffers the renderer has played. */
static void collect_waves(void)
{
	if (osGetTime() != updated_at)
		update_driver();
	for (int i = 0; i < WAVE_BUFFERS; i++) {
		if (track.wave_submitted[i] && !wave_busy(i)) {
			size_t frames = (size_t)track.waves[i].end_sample_offset;
			track.completed_audio_frames += frames;
			voice_done_frames += frames;
			track.wave_submitted[i] = false;
		}
	}
}

static int queued_waves(void)
{
	int count = 0;
	for (int i = 0; i < WAVE_BUFFERS; i++)
		if (track.wave_submitted[i])
			count++;
	return count;
}

static int free_wave_index(void)
{
	for (int i = 0; i < WAVE_BUFFERS; i++)
		if (!track.wave_submitted[i] && !wave_busy(i))
			return i;
	return -1;
}

/* Queues the PCM gathered so far in wave buffer `index`. */
static void submit_pcm(int index)
{
	if (!make_voice((int)track.info.sample_rate)) {
		fail(STR_ERR_NDSP);
		return;
	}
	AudioDriverWaveBuf *wave = &track.waves[index];
	uint8_t *data = pool + (size_t)index * BUFFER_BYTES;
	memcpy(data, track.pcm, track.pcm_frames * 4);
	armDCacheFlush(data, BUFFER_BYTES);
	wave->data_raw = data;
	wave->size = track.pcm_frames * 4;
	wave->start_sample_offset = 0;
	wave->end_sample_offset = (s32)track.pcm_frames;
	LightLock_Lock(&drv_lock);
	bool queued = audrvVoiceAddWaveBuf(&drv, VOICE, wave);
	audrvUpdate(&drv);
	LightLock_Unlock(&drv_lock);
	if (!queued) {
		fail(STR_ERR_NDSP);
		return;
	}
	track.wave_submitted[index] = true;
	track.total_audio_frames += track.pcm_frames;
	track.pcm_frames = 0;
}

/* The last buffer has sounded. Repeating the track, it starts over. */
static pump_step reach_end(void)
{
	if (!track.total_audio_frames)
		return fail(STR_ERR_NO_AUDIO);
	if (track.p.loop) {
		rewind_track();
		return PUMP_AGAIN;
	}
	track.end = AUDIO_FINISHED;
	return PUMP_YIELD;
}

/* One step of download -> Vorbis -> PCM -> wave buffers. */
static pump_step pump_once(void)
{
	track_stream *ts = track.p.stream;

	collect_waves();

	/* Read before what is there: a download that ends in between must not
	 * look like one that stopped short. */
	bool download_over = worker_finished(track.p.download);
	size_t available = track_stream_available(ts, track.source_pos);
	if (ts->data && available > track.source_pos &&
	    track.input_len < INPUT_CAPACITY) {
		size_t copy = available - track.source_pos;
		if (copy > INPUT_CAPACITY - track.input_len)
			copy = INPUT_CAPACITY - track.input_len;
		memcpy(track.input + track.input_len, ts->data + track.source_pos,
		       copy);
		track.input_len += copy;
		track.source_pos += copy;
	}

	if (!track.decoder && track.input_len > 0) {
		int consumed = 0;
		int vorbis_error = 0;
		track.decoder = stb_vorbis_open_pushdata(track.input,
		                                         (int)track.input_len,
		                                         &consumed, &vorbis_error,
		                                         NULL);
		if (track.decoder) {
			if (consumed < 0 || (size_t)consumed > track.input_len)
				return fail(STR_ERR_DECODER_OFFSET);
			memmove(track.input, track.input + consumed,
			        track.input_len - (size_t)consumed);
			track.input_len -= (size_t)consumed;
			track.info = stb_vorbis_get_info(track.decoder);
			if ((track.info.channels != 1 && track.info.channels != 2) ||
			    track.info.sample_rate == 0)
				return fail_with(STR_ERR_VORBIS_CHANNELS_FMT,
				                 track.info.channels);
			track.decoder_open = true;
		} else if (vorbis_error != VORBIS_need_more_data) {
			return fail_with(STR_ERR_VORBIS_OPEN_FMT, vorbis_error);
		}
	}

	int wave_index = free_wave_index();
	if (track.pcm_frames == FRAMES_PER_BUFFER) {
		if (wave_index < 0)
			return PUMP_YIELD;
		submit_pcm(wave_index);
		return PUMP_SENT;
	}

	if (track.decoded && track.decoded_offset < track.decoded_samples) {
		size_t amount = (size_t)(track.decoded_samples -
		                         track.decoded_offset);
		size_t room = FRAMES_PER_BUFFER - track.pcm_frames;
		if (amount > room)
			amount = room;
		for (size_t i = 0; i < amount; i++) {
			for (int channel = 0; channel < 2; channel++) {
				int source = track.info.channels == 1 ? 0 : channel;
				float sample = track.decoded[source]
				                            [track.decoded_offset + (int)i];
				if (sample > 1.0f) sample = 1.0f;
				if (sample < -1.0f) sample = -1.0f;
				int value = (int)(sample * 32767.0f);
				track.pcm[(track.pcm_frames + i) * 2 + channel] =
					(int16_t)value;
			}
		}
		track.decoded_offset += (int)amount;
		track.pcm_frames += amount;
		if (track.decoded_offset == track.decoded_samples) {
			track.decoded = NULL;
			track.decoded_samples = track.decoded_offset = 0;
		}
		return PUMP_AGAIN;
	}

	bool decoder_needs_more = track.decoder_open && track.input_len == 0;
	if (track.decoder && track.input_len > 0) {
		int channels = 0;
		int samples = 0;
		int used = stb_vorbis_decode_frame_pushdata(
		               track.decoder, track.input, (int)track.input_len,
		               &channels, &track.decoded, &samples);
		if (used < 0 || (size_t)used > track.input_len)
			return fail(STR_ERR_DECODER_BLOCK);
		if (used > 0) {
			memmove(track.input, track.input + used,
			        track.input_len - (size_t)used);
			track.input_len -= (size_t)used;
		}
		if (samples > 0) {
			if (channels != track.info.channels)
				return fail(STR_ERR_CHANNELS_CHANGED);
			track.decoded_samples = samples;
			track.decoded_offset = 0;
			if (track.seek_sync)
				seek_settle(samples);
			return PUMP_AGAIN;
		}
		if (used > 0)
			return PUMP_AGAIN;
		decoder_needs_more = true;
	}

	available = track_stream_available(ts, track.source_pos);
	/* The end of the file, or a download that stopped before the bytes the
	 * decoder needs next. */
	bool at_end = ts->len && track.source_pos >= ts->len;
	bool stuck = download_over && !at_end && available <= track.source_pos;
	bool no_more_data = (at_end || stuck) &&
	                    (!track.decoder_open || decoder_needs_more);
	if (no_more_data && !track.eof) {
		if (stuck || ts->dl_failed)
			return fail(STR_ERR_DOWNLOAD_FAILED_FMT);
		if (!track.decoder_open)
			return fail(STR_ERR_NO_VORBIS);
		track.input_len = 0;
		track.eof = true;
	}

	if (track.input_len == INPUT_CAPACITY)
		return fail(STR_ERR_VORBIS_TOO_LARGE);
	if (track.eof && track.pcm_frames == 0 && !track.final_wave_submitted)
		track.final_wave_submitted = true;
	if (track.eof && track.pcm_frames > 0 && !track.final_wave_submitted) {
		wave_index = free_wave_index();
		if (wave_index >= 0) {
			submit_pcm(wave_index);
			track.final_wave_submitted = true;
			return PUMP_SENT;
		}
	}
	if (track.eof && track.pcm_frames == 0 && track.final_wave_submitted) {
		for (int i = 0; i < WAVE_BUFFERS; i++)
			if (track.wave_submitted[i])
				return PUMP_YIELD;
		return reach_end();
	}
	return PUMP_YIELD;
}

static uint32_t position_ms(void)
{
	if (!track.decoder_open || !track.info.sample_rate)
		return 0;
	collect_waves();
	size_t played_frames = track.completed_audio_frames;
	LightLock_Lock(&drv_lock);
	if (voice_ready && !want_paused) {
		/* How far into the buffer that is sounding. */
		size_t counted = audrvVoiceGetPlayedSampleCount(&drv, VOICE);
		if (counted > voice_done_frames && queued_waves() > 0) {
			size_t into = counted - voice_done_frames;
			played_frames += into < FRAMES_PER_BUFFER ? into
			                                          : FRAMES_PER_BUFFER;
		}
		track.displayed_played_frames = played_frames;
	} else {
		played_frames = track.displayed_played_frames;
	}
	LightLock_Unlock(&drv_lock);
	return (uint32_t)((uint64_t)played_frames * 1000 /
	                  track.info.sample_rate);
}

static void publish(void)
{
	audio_status now = {
		.end = track.end,
		.error = track.error,
		.error_code = track.error_code,
		.decoder_open = track.decoder_open,
		.resume_pending = track.p.resume_ms != 0,
		.sounded = track.total_audio_frames > 0,
		.position_ms = position_ms(),
		.source_pos = track.source_pos,
	};
	LightLock_Lock(&lock);
	status = now;
	LightLock_Unlock(&lock);
}

static bool next_command(audio_cmd *cmd)
{
	LightLock_Lock(&lock);
	bool any = audio_queue_pop(&commands, cmd);
	LightLock_Unlock(&lock);
	return any;
}

static void audio_thread(void *arg)
{
	(void)arg;
	for (;;) {
		audio_cmd cmd;
		while (next_command(&cmd)) {
			switch (cmd.kind) {
			case AUDIO_CMD_START:
				active = true;
				break;
			case AUDIO_CMD_STOP:
				active = false;
				drop_voice();
				LightEvent_Signal(&stopped);
				break;
			case AUDIO_CMD_REWIND:
				if (active)
					rewind_track();
				break;
			case AUDIO_CMD_SEEK:
				if (active)
					seek_permille(cmd.value);
				break;
			case AUDIO_CMD_LOOP:
				track.p.loop = cmd.value != 0;
				break;
			case AUDIO_CMD_QUIT:
				drop_voice();
				return;
			}
		}
		if (!active) {
			LightEvent_Wait(&wake);
			continue;
		}
		pump_step step = PUMP_YIELD;
		if (track.end == AUDIO_PLAYING) {
			/* The download fills the holes after where the decoder
			 * reads first. */
			track_stream_hint(track.p.stream, track.source_pos);
			step = pump_once();
			if (track.end == AUDIO_PLAYING)
				resume_tick();
		}
		publish();
		if (step == PUMP_AGAIN ||
		    (step == PUMP_SENT && queued_waves() < COMFORT_BUFFERS))
			continue;
		LightEvent_WaitTimeout(&wake, IDLE_WAIT_NS);
	}
}

/* --- The main thread's side -------------------------------------------- */

static void post(audio_cmd_kind kind, int value)
{
	audio_cmd cmd = { kind, value };
	for (;;) {
		LightLock_Lock(&lock);
		bool sent = audio_queue_push(&commands, cmd);
		LightLock_Unlock(&lock);
		LightEvent_Signal(&wake);
		if (sent)
			return;
		svcSleepThread(IDLE_WAIT_NS);
	}
}

/* The renderer, its memory pool and the sink to the console's output. */
static bool renderer_open(void)
{
	pool = memalign(AUDREN_MEMPOOL_ALIGNMENT, POOL_BYTES);
	if (!pool)
		return false;
	memset(pool, 0, POOL_BYTES);
	armDCacheFlush(pool, POOL_BYTES);
	if (R_FAILED(audrenInitialize(&renderer_config)))
		goto no_renderer;
	if (R_FAILED(audrvCreate(&drv, &renderer_config, 2)))
		goto no_driver;
	int id = audrvMemPoolAdd(&drv, pool, POOL_BYTES);
	static const u8 channels[] = { 0, 1 };
	if (id < 0 || !audrvMemPoolAttach(&drv, id) ||
	    audrvDeviceSinkAdd(&drv, AUDREN_DEFAULT_DEVICE_NAME, 2,
	                       channels) < 0 ||
	    R_FAILED(audrvUpdate(&drv)) ||
	    R_FAILED(audrenStartAudioRenderer()))
		goto no_start;
	return true;
no_start:
	audrvClose(&drv);
no_driver:
	audrenExit();
no_renderer:
	free(pool);
	pool = NULL;
	return false;
}

static void renderer_close(void)
{
	if (!audren_up)
		return;
	audrvClose(&drv);
	audrenExit();
	free(pool);
	pool = NULL;
	audren_up = false;
}

/* The renderer is set up once and kept for the whole run. */
bool audio_open(void)
{
	if (!audren_up) {
		LightLock_Init(&drv_lock);
		audren_up = renderer_open();
	}
	if (audren_up && !thread) {
		LightLock_Init(&lock);
		LightEvent_Init(&wake, RESET_ONESHOT);
		LightEvent_Init(&stopped, RESET_ONESHOT);
		/* Above the calling thread (lower number = higher priority). */
		s32 priority = 0x30;
		if (R_FAILED(svcGetThreadPriority(&priority, CUR_THREAD_HANDLE)))
			priority = 0x30;
		thread = threadCreate(audio_thread, NULL, AUDIO_STACK,
		                      priority > 0x19 ? priority - 1 : 0x18, -2,
		                      false);
	}
	return audren_up && thread != NULL;
}

void audio_close(void)
{
	audio_unload();
	if (thread) {
		post(AUDIO_CMD_QUIT, 0);
		threadJoin(thread, U64_MAX);
		threadFree(thread);
		thread = NULL;
	}
	renderer_close();
}

void audio_set_mono(bool mono)
{
	if (!audren_up) {
		sound_mono = mono;
		return;
	}
	LightLock_Lock(&drv_lock);
	sound_mono = mono;
	if (voice_ready) {
		apply_mix();
		audrvUpdate(&drv);
	}
	LightLock_Unlock(&drv_lock);
}

bool audio_alloc(void)
{
	track.input = malloc(INPUT_CAPACITY);
	return track.input != NULL;
}

void audio_start(const audio_params *params)
{
	track.p = *params;
	for (int i = 0; i < WAVE_BUFFERS; i++)
		track.waves[i].state = AudioDriverWaveBufState_Free;
	track.source_pos = SPOTIFY_OGG_HEADER;
	track.end = AUDIO_PLAYING;
	loaded = true;
	audio_volume(params->volume);
	audio_pause(params->paused || params->resume_ms);
	loop_sent = params->loop;
	LightLock_Lock(&lock);
	status = (audio_status){
		.resume_pending = params->resume_ms != 0,
		.source_pos = SPOTIFY_OGG_HEADER,
	};
	LightLock_Unlock(&lock);
	post(AUDIO_CMD_START, 0);
}

void audio_unload(void)
{
	if (loaded) {
		post(AUDIO_CMD_STOP, 0);
		/* The thread has faded the voice out and dropped it. */
		LightEvent_Wait(&stopped);
		loaded = false;
		secure_clear(pool, POOL_BYTES);
	}
	if (track.decoder)
		stb_vorbis_close(track.decoder);
	if (track.input) {
		secure_clear(track.input, INPUT_CAPACITY);
		free(track.input);
	}
	secure_clear(&track, sizeof(track));
}

bool audio_loaded(void)
{
	return loaded;
}

void audio_pause(bool paused)
{
	if (!loaded)
		return;
	LightLock_Lock(&drv_lock);
	want_paused = paused;
	if (voice_ready) {
		audrvVoiceSetPaused(&drv, VOICE, paused);
		audrvUpdate(&drv);
	}
	LightLock_Unlock(&drv_lock);
}

void audio_volume(float volume)
{
	if (!loaded)
		return;
	LightLock_Lock(&drv_lock);
	want_volume = volume;
	if (voice_ready) {
		audrvVoiceSetVolume(&drv, VOICE, volume);
		audrvUpdate(&drv);
	}
	LightLock_Unlock(&drv_lock);
}

void audio_loop(bool loop)
{
	if (!loaded || loop == loop_sent)
		return;
	loop_sent = loop;
	post(AUDIO_CMD_LOOP, loop);
}

void audio_seek(int permille)
{
	if (loaded)
		post(AUDIO_CMD_SEEK, permille);
}

void audio_rewind(void)
{
	if (loaded)
		post(AUDIO_CMD_REWIND, 0);
}

audio_status audio_read(void)
{
	if (!loaded)
		return (audio_status){0};
	LightLock_Lock(&lock);
	audio_status now = status;
	LightLock_Unlock(&lock);
	return now;
}
