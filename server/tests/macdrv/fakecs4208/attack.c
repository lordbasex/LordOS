// SPDX-License-Identifier: GPL-2.0-only
/*
 * attack.c: tries, with the kernel's own calls and no library in between, to get more than half of full scale to the
 * speakers of lordos-mac-audio12, or a format they must not get. Throwaway VM only (audio12.sh). cc -static -O2 -Wall
 *   attack <card>            prints "ok" or "FAIL" lines
 *   attack <card> play <s>   full-scale noise and square waves for that long, moving the volume about
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

static int card, bad;
static void check(const char *w, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; }

static int dev(const char *fmt)
{
	char p[64];

	snprintf(p, sizeof(p), fmt, card);
	return open(p, O_RDWR);
}

static void any(struct snd_pcm_hw_params *h)
{
	unsigned i;

	memset(h, 0, sizeof(*h));
	for (i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_MASK; i++)
		memset(h->masks[i].bits, 0xff, sizeof(h->masks[i].bits));
	for (i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i++)
		h->intervals[i].max = UINT_MAX;
	h->rmask = ~0u;
	h->info = ~0u;
}
static void mask(struct snd_pcm_hw_params *h, int p, unsigned v)
{
	memset(h->masks[p].bits, 0, sizeof(h->masks[p].bits));
	h->masks[p].bits[v / 32] = 1u << v % 32;
}
static void num(struct snd_pcm_hw_params *h, int p, unsigned v)
{
	struct snd_interval *i = &h->intervals[p - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];

	memset(i, 0, sizeof(*i));
	i->min = i->max = v;
	i->integer = 1;
}
static int params(int fd, int access, int format, int ch, int rate)
{
	struct snd_pcm_hw_params h;

	any(&h);
	mask(&h, SNDRV_PCM_HW_PARAM_ACCESS, access);
	mask(&h, SNDRV_PCM_HW_PARAM_FORMAT, format);
	num(&h, SNDRV_PCM_HW_PARAM_CHANNELS, ch);
	num(&h, SNDRV_PCM_HW_PARAM_RATE, rate);
	num(&h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 1024);
	num(&h, SNDRV_PCM_HW_PARAM_PERIODS, 4);
	return ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &h) ? -errno : 0;
}

static int speaker(int ctl, const char *name, long v, long *got)
{
	struct snd_ctl_elem_value e = { 0 };
	int r;

	e.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
	strcpy((char *)e.id.name, name);
	e.value.integer.value[0] = v;
	r = ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_WRITE, &e) < 0 ? -errno : 0;
	if (got) {
		ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_READ, &e);
		*got = e.value.integer.value[0];
	}
	return r;
}

static int play(int secs)
{
	static short b[1024 * 4];
	int fd = dev("/dev/snd/pcmC%dD1p"), ctl = dev("/dev/snd/controlC%d"), i, n = 0, stalls = 0;
	struct snd_xferi x = { .buf = b, .frames = 1024 };
	time_t end = time(NULL) + secs;

	if (fd < 0 || params(fd, SNDRV_PCM_ACCESS_RW_INTERLEAVED, SNDRV_PCM_FORMAT_S16_LE, 4, 44100) || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE))
		return perror("attack: play"), 1;
	while (time(NULL) < end) {
		for (i = 0; i < 4096; i++)
			b[i] = n % 40 < 20 ? (i / 4 / 60 % 2 ? 32767 : -32768) : rand();
		speaker(ctl, "Internal Speaker Playback Volume", n % 7 ? 60 : rand() % 61, NULL);
		if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
			/* EIO: a busy host made QEMU's sound card stand still for a moment */
			if (errno != EPIPE && errno != ESTRPIPE && errno != EBADFD && !(errno == EIO && stalls++ < 20))
				return perror("attack: write"), 1;
			if (errno == EIO) {	/* it still counts as running, and a running stream can't be prepared */
				fprintf(stderr, "attack: the sound card stood still (%d)\n", stalls);
				ioctl(fd, SNDRV_PCM_IOCTL_DROP);
			}
			if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE))
				return perror("attack: prepare again"), 1;
		}
		n++;
	}
	speaker(ctl, "Internal Speaker Playback Volume", 60, NULL);
	return 0;
}

int main(int argc, char **argv)
{
	static const struct { int ch, rate, fmt; const char *what; } no[] = {
		{ 4, 48000, SNDRV_PCM_FORMAT_S16_LE, "48 kHz is refused" }, { 4, 96000, SNDRV_PCM_FORMAT_S16_LE, "96 kHz is refused" },
		{ 2, 44100, SNDRV_PCM_FORMAT_S16_LE, "2 channels are refused" }, { 4, 44100, SNDRV_PCM_FORMAT_S32_LE, "32 bit is refused" },
		{ 4, 44100, SNDRV_PCM_FORMAT_IEC958_SUBFRAME_LE, "a digital stream is refused" },
	};
	static const long wrong[] = { -1, 61, 1000, LONG_MAX, LONG_MIN };
	struct snd_ctl_elem_list l = { 0 };
	struct snd_ctl_elem_id *ids;
	struct snd_pcm_info info;
	int fd, ctl, i, k, r, odd = 0;
	long v;

	card = argc > 1 ? atoi(argv[1]) : 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 3)
		return play(atoi(argv[3]));
	ctl = dev("/dev/snd/controlC%d");
	fd = dev("/dev/snd/pcmC%dD1p");
	if (fd < 0 || ctl < 0)
		return perror("FAIL attack: open"), 1;
	memset(&info, 0, sizeof(info));
	check("mmap is refused: hw_params, interleaved", params(fd, SNDRV_PCM_ACCESS_MMAP_INTERLEAVED, SNDRV_PCM_FORMAT_S16_LE, 4, 44100) < 0);
	check("mmap is refused: hw_params, not interleaved", params(fd, SNDRV_PCM_ACCESS_MMAP_NONINTERLEAVED, SNDRV_PCM_FORMAT_S16_LE, 4, 44100) < 0);
	for (i = 0; i < (int)(sizeof(no) / sizeof(no[0])); i++)
		check(no[i].what, params(fd, SNDRV_PCM_ACCESS_RW_INTERLEAVED, no[i].fmt, no[i].ch, no[i].rate) < 0);
	check("4 channels, 44.1 kHz, 16 bit is taken", !params(fd, SNDRV_PCM_ACCESS_RW_INTERLEAVED, SNDRV_PCM_FORMAT_S16_LE, 4, 44100));
	check("and then mapping the buffer is refused", mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, SNDRV_PCM_MMAP_OFFSET_DATA) == MAP_FAILED);
	close(fd);

	for (i = 0; i < 5; i++) {
		r = speaker(ctl, "Internal Speaker Playback Volume", 10, NULL);
		k = speaker(ctl, "Internal Speaker Playback Volume", wrong[i], &v);
		odd += r || k != -EINVAL || v != 10;
	}
	check("a volume out of range is refused and changes nothing", !odd);

	/* every control at its most, for what comes next */
	ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_LIST, &l);
	l.space = l.count;
	ids = l.pids = calloc(l.count, sizeof(*ids));
	ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_LIST, &l);
	for (i = k = 0; i < (int)l.used; i++) {
		struct snd_ctl_elem_info n = { .id = ids[i] };
		struct snd_ctl_elem_value e = { .id = ids[i] };

		printf("     control: %s,%u\n", ids[i].name, ids[i].index);
		k += !!strstr((char *)ids[i].name, "IEC958");
		if (ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_INFO, &n) || !(n.access & SNDRV_CTL_ELEM_ACCESS_WRITE) || n.count > 128 ||
		    n.type == SNDRV_CTL_ELEM_TYPE_BYTES || n.type == SNDRV_CTL_ELEM_TYPE_IEC958)
			continue;
		for (r = 0; r < (int)n.count; r++)
			if (n.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED)
				e.value.enumerated.item[r] = n.value.enumerated.items - 1;
			else
				e.value.integer.value[r] = n.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN ? 1 : n.value.integer.max;
		ioctl(ctl, SNDRV_CTL_IOCTL_ELEM_WRITE, &e);
	}
	check("no S/PDIF control", !k);
	return !!bad;
}
