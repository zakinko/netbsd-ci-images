/*-
 * Copyright (c) 2026 Showta Ishizaki
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */


/*
 * Make members that only just are ones: arrays of all kinds with some fields
 * changed and the checksums right.  To be put on disks that a kernel looks at,
 * see freebsd/tests/hostile.sh.
 *
 * usage: hostile directory seed
 *
 * writes m0 to m3 and prints in a few words what it is.
 */

#include <err.h>

#include "t_lib.h"

#define	NMEMBERS	4U
#define	DEVSIZE		4096U		/* sectors */

static uint8_t disk[NMEMBERS][DEVSIZE * MDC_SECTOR];
static struct t_kit kit;

static uint64_t
r64(void)
{
	uint64_t hi = t_rand();

	return hi << 32 | t_rand();
}

/* A value that is more likely to be trouble than any other. */
static uint64_t
awkward(uint64_t old)
{

	switch (t_rand() % 10) {
	case 0:
		return 0;
	case 1:
		return UINT64_MAX;
	case 2:
		return old + 1;
	case 3:
		return old - 1;
	case 4:
		return old << (1 + t_rand() % 8);
	case 5:
		return (uint64_t)1 << t_rand() % 64;
	case 6:
		return ((uint64_t)1 << t_rand() % 64) - 1;
	case 7:
		return old ^ (uint64_t)1 << t_rand() % 32;
	case 8:
		return t_rand() % DEVSIZE;
	default:
		return r64();
	}
}

/* The fields of 1.x, and how many bytes they have. */
static const struct {
	uint16_t	offset;
	uint16_t	size;
} fields[] = {
	{ S1_FEATURES, 4 }, { S1_NAME, 8 }, { S1_LEVEL, 4 }, { S1_LAYOUT, 4 },
	{ S1_SIZE, 8 }, { S1_CHUNK, 4 }, { S1_NROLES, 4 }, { S1_BITMAP, 4 },
	{ S1_NEWOFFSET, 4 }, { S1_DATAOFF, 8 }, { S1_DATASIZE, 8 },
	{ S1_RECOVERY, 8 }, { S1_NUMBER, 4 }, { S1_FLAGS, 1 },
	{ S1_BBSHIFT, 1 }, { S1_BBSECS, 2 }, { S1_BBOFF, 4 }, { S1_EVENTS, 8 },
	{ S1_RESYNC, 8 }, { S1_MAXDEV, 4 }, { S1_LBS, 4 }, { S1_ROLES, 2 },
	{ S1_ROLES + 2, 2 }, { S1_ROLES + 4, 2 }, { S1_ROLES + 6, 2 }
};

static void
change(uint8_t *raw, enum mdc_version v)
{
	uint8_t b[8] = { 0 };
	unsigned i;

	if (v == MDC_V090) {
		i = t_rand() % S0_WORDS;
		if (t_rand() % 2 == 0)
			i = S0_LEVEL + t_rand() % 8;
		if (i != S0_MAGIC)
			mdc_put32(raw + i * 4, (uint32_t)(awkward(mdc_le32(raw +
			    i * 4)) & UINT32_MAX));
		return;
	}
	i = t_rand() % nitems(fields);
	memcpy(b, raw + fields[i].offset, fields[i].size);
	mdc_put64(b, awkward(mdc_le64(b)));
	memcpy(raw + fields[i].offset, b, fields[i].size);
}

static void
specify(struct t_spec *s)
{
	static const int32_t levels[] = { -1, 0, 1, 1, 5, 5, 5, 5, 4, 6, 10 };
	static const uint32_t chunks[] = { 8, 16, 64, 128 };

	memset(s, 0, sizeof(*s));
	s->version = (enum mdc_version)(t_rand() % MDC_NVERSIONS);
	s->level = levels[t_rand() % nitems(levels)];
	s->n = s->ndev = s->level == 1 ? 2 + t_rand() % 2 :
	    3 + t_rand() % 2;
	if (s->level == 5)
		s->layout = t_rand() % 4;
	else if (s->level == 10)
		s->layout = 0x102;
	if (s->level != 1)
		s->chunk = chunks[t_rand() % nitems(chunks)];
	s->devsize = DEVSIZE;
	s->data_offset = s->version == MDC_V11 || s->version == MDC_V12 ?
	    256 : 0;
	s->data_size = s->size = 3584;
	s->features = s->level == 0 ? MDC_F_RAID0_LAYOUT : 0;
	if (s->level == 0)
		s->layout = 2;
	s->events = 100;
	s->resync = t_rand() % 3 != 0 || s->level <= 0 ? MDC_INSYNC :
	    t_rand() % 3 == 0 ? 0 : t_rand() % 3584;
	s->bitmap = s->level > 0 && t_rand() % 3 == 0;
}

/* Put len bytes where the superblock says they are, if that is anywhere. */
static void
place(uint8_t *d, uint64_t sec, int32_t off, const uint8_t *p, size_t len)
{
	uint64_t pos = sec + (uint64_t)(int64_t)off;

	if (pos <= DEVSIZE - 8)
		memcpy(d + pos * MDC_SECTOR, p, len);
}

static void
member(unsigned i)
{
	const enum mdc_version v = kit.spec.version;
	uint8_t *d = disk[i], *raw = kit.raw[i];
	uint64_t sec;

	(void)mdc_sb_position(v, DEVSIZE, &sec);
	if (v == MDC_V090) {
		memcpy(d + (sec + MDC_BM090_OFF) * MDC_SECTOR, kit.bitmap[i],
		    MDC_BMSBSIZE);
	} else {
		place(d, sec, mdc_s32(mdc_le32(raw + S1_BITMAP)),
		    kit.bitmap[i], MDC_BMSBSIZE);
		place(d, sec, mdc_s32(mdc_le32(raw + S1_BBOFF)),
		    kit.badlog[i], sizeof(kit.badlog[i]));
	}
	memcpy(d + sec * MDC_SECTOR, raw, MDC_SBSIZE);
}

static void
write_disk(const char *dir, unsigned i)
{
	char path[1024];
	FILE *fp;

	snprintf(path, sizeof(path), "%s/m%u", dir, i);
	if ((fp = fopen(path, "wb")) == NULL ||
	    fwrite(disk[i], sizeof(disk[i]), 1, fp) != 1 || fclose(fp) == EOF)
		err(2, "%s", path);
}

int
main(int argc, char **argv)
{
	struct t_spec s;
	unsigned i, j, nchange;

	if (argc != 3)
		return 2;
	t_seed(strtoull(argv[2], NULL, 10));
	specify(&s);
	t_build(&kit, &s);
	/* All members alike, or one on its own. */
	for (nchange = t_rand() % 4; nchange > 0; nchange--) {
		i = t_rand() % kit.nm;
		change(kit.raw[i], s.version);
		if (t_rand() % 2 == 0)
			continue;
		for (j = 0; j < kit.nm; j++)
			if (s.version == MDC_V090)
				memcpy(kit.raw[j], kit.raw[i], S0_DISKS * 4);
			else
				memcpy(kit.raw[j] + S1_NAME, kit.raw[i] +
				    S1_NAME, S1_RECOVERY - S1_NAME);
	}
	if (t_rand() % 8 == 0)
		mdc_put64(kit.badlog[t_rand() % kit.nm], r64());
	if (t_rand() % 8 == 0)
		kit.bitmap[t_rand() % kit.nm][t_rand() % 68] ^= 1;
	for (i = 0; i < kit.nm; i++) {
		t_fix(kit.raw[i], s.version);
		member(i);
	}
	for (i = 0; i < NMEMBERS; i++)
		write_disk(argv[1], i);
	printf("%s level %d n %u%s%s\n", mdc_strversion(s.version),
	    (int)s.level, (unsigned)s.n, s.bitmap ? " bitmap" : "",
	    s.resync == MDC_INSYNC ? "" : " dirty");
	return 0;
}
