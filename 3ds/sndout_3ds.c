/*
 * 3DS sound output using NDSP (needs sdmc:/3ds/dspfirm.cdc)
 *
 * This work is licensed under the terms of any of these licenses
 * (at your option):
 *  - GNU GPL, version 2 or later.
 *  - GNU LGPL, version 2.1 or later.
 *  - MAME license.
 * See the COPYING file in the top-level directory.
 */

#include <string.h>
#include <3ds/types.h>
#include <3ds/result.h>
#include <3ds/allocator/linear.h>
#include <3ds/services/dsp.h>
#include <3ds/svc.h>
#include <3ds/ndsp/ndsp.h>
#include <3ds/ndsp/channel.h>

#include "sndout_3ds.h"

#define CHANNEL 0
#define NBUFS 16
#define BUF_FRAMES 512 // ~11.6ms each at 44kHz
#define PREBUF 3       // after an underrun, start once this many are ready

static ndspWaveBuf wbufs[NBUFS];
static s16 *wmem;
static int fill_i, fill_pos, submit_i, full_count;
static int inited, started, g_stereo;

static int busy_count(void)
{
	int i, n = 0;
	for (i = 0; i < NBUFS; i++)
		if (wbufs[i].status == NDSP_WBUF_QUEUED || wbufs[i].status == NDSP_WBUF_PLAYING)
			n++;
	return n;
}

int sndout_3ds_init(void)
{
	if (inited)
		return 0;
	if (R_FAILED(ndspInit()))
		return -1;

	// enough for stereo
	wmem = linearAlloc(NBUFS * BUF_FRAMES * 4);
	if (wmem == NULL) {
		ndspExit();
		return -1;
	}
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	inited = 1;
	return 0;
}

void sndout_3ds_exit(void)
{
	if (!inited)
		return;
	sndout_3ds_stop();
	ndspExit();
	linearFree(wmem);
	wmem = NULL;
	inited = 0;
}

int sndout_3ds_start(int rate, int stereo)
{
	float mix[12] = { 1.0f, 1.0f, };
	int frame_size = stereo ? 4 : 2;
	int i;

	if (!inited)
		return -1;
	if (started)
		sndout_3ds_stop();

	g_stereo = stereo;
	frame_size = stereo ? 4 : 2;
	memset(wmem, 0, NBUFS * BUF_FRAMES * 4);
	memset(wbufs, 0, sizeof(wbufs));
	for (i = 0; i < NBUFS; i++) {
		wbufs[i].data_pcm16 = (s16 *)((u8 *)wmem + i * BUF_FRAMES * frame_size);
		wbufs[i].nsamples = BUF_FRAMES;
		wbufs[i].status = NDSP_WBUF_DONE;
	}
	fill_i = fill_pos = submit_i = full_count = 0;

	ndspChnReset(CHANNEL);
	ndspChnSetInterp(CHANNEL, NDSP_INTERP_LINEAR);
	ndspChnSetRate(CHANNEL, (float)rate);
	ndspChnSetFormat(CHANNEL, stereo ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(CHANNEL, mix);
	started = 1;
	return 0;
}

void sndout_3ds_stop(void)
{
	if (!started)
		return;
	ndspChnReset(CHANNEL);
	started = 0;
}

// more than half of the buffers are queued (or not started)
int sndout_3ds_busy(void)
{
	if (!started)
		return 1;
	return busy_count() >= NBUFS / 2;
}

// wait until there's room for more
void sndout_3ds_wait(void)
{
	if (!started)
		return;
	while (sndout_3ds_busy())
		svcSleepThread(1000000);
}

int sndout_3ds_write_nb(const void *data, int bytes)
{
	int frame_size = g_stereo ? 4 : 2;
	int frames = bytes / frame_size;
	const u8 *src = data;
	int done = 0, n;

	if (!started)
		return bytes;

	while (frames > 0) {
		ndspWaveBuf *wb = &wbufs[fill_i];
		if (fill_pos == 0 && (wb->status == NDSP_WBUF_QUEUED
		    || wb->status == NDSP_WBUF_PLAYING || full_count == NBUFS))
			break; // overflow, drop the rest
		n = BUF_FRAMES - fill_pos;
		if (n > frames)
			n = frames;
		memcpy((u8 *)wb->data_pcm16 + fill_pos * frame_size, src, n * frame_size);
		src += n * frame_size;
		frames -= n;
		done += n;
		fill_pos += n;
		if (fill_pos == BUF_FRAMES) {
			fill_pos = 0;
			fill_i = (fill_i + 1) % NBUFS;
			full_count++;
		}
	}

	if (full_count == 0)
		return done * frame_size;
	if (full_count < PREBUF && busy_count() == 0)
		return done * frame_size;
	for (; full_count > 0; full_count--) {
		ndspWaveBuf *wb = &wbufs[submit_i];
		// (DSP_FlushDataCache() is a slow IPC)
		svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)wb->data_pcm16,
			BUF_FRAMES * frame_size);
		wb->nsamples = BUF_FRAMES;
		ndspChnWaveBufAdd(CHANNEL, wb);
		submit_i = (submit_i + 1) % NBUFS;
	}
	return done * frame_size;
}
