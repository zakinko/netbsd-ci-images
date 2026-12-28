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
 * tests/vectors/assembly.tsv: make each case again, on made-up superblocks,
 * and compare our decision with what Linux did.  We may be stricter, but
 * only where the table below says so; we must never accept more.
 *
 * usage: t_assembly assembly.tsv
 */

#include "t_lib.h"

#define	ALL	0xffU

/* Which way we differ from Linux, and why. */
enum differ {
	REFUSE,			/* Linux assembles, we do not */
	READONLY,		/* we read, but do not write */
	DROP,			/* we do without a member Linux takes */
	RESYNC			/* we assume a lower position */
};

static const struct {
	const char	*name;
	enum differ	how;
	enum mdc_error	why;
} differs[] = {
	/* 3.3: refuse members that contradict each other. */
	{ "max_dev-1920", REFUSE, MDC_E_DISAGREE },
	{ "raid_disks-differ", REFUSE, MDC_E_DISAGREE },
	{ "disagree-n", REFUSE, MDC_E_DISAGREE },
	{ "v90-chunk-differs", REFUSE, MDC_E_DISAGREE },
	{ "disagree-ev-equal-resync-m0", RESYNC, MDC_OK },
	/* 3.5: all ones do not come from Linux. */
	{ "v90-dirty-ro", RESYNC, MDC_OK },
	/* 3.2 */
	{ "same-dev-number", REFUSE, MDC_E_DUPROLE },
	/* 1.4 item 10 */
	{ "data_size-10", DROP, MDC_E_SIZE },
	{ "r5-size-over", REFUSE, MDC_E_NOMEMBER },
	{ "r5-dsize-under", REFUSE, MDC_E_NOMEMBER },
	/* 7.3 */
	{ "f32-alone", REFUSE, MDC_E_RESHAPE },
	{ "f64-new_offset-0", REFUSE, MDC_E_RESHAPE },
	{ "f128-alone", DROP, MDC_E_FEATCOMBO },
	{ "f256-no-bm", REFUSE, MDC_E_CLUSTERED },
	{ "f512-raid1", REFUSE, MDC_E_JOURNAL },
	{ "f1024-raid1", REFUSE, MDC_E_PPL },
	/* 6.4 */
	{ "r10-f3-7-set1", REFUSE, MDC_E_LAYOUT },
	/* 7.2 item 1: reading goes on without a usable bitmap. */
	{ "bm-magic", READONLY, MDC_E_BITMAP },
	{ "bm-version-3", READONLY, MDC_E_BITMAPVER },
	{ "bm-version-5", READONLY, MDC_E_BITMAPVER },
	{ "bm-version-6", READONLY, MDC_E_BITMAPVER },
	{ "bm-version-7", READONLY, MDC_E_BITMAPVER },
	{ "bm-chunk-3000", READONLY, MDC_E_BITMAP },
	{ "bm-chunk-256", READONLY, MDC_E_BITMAP },
	{ "bm-sleep-0", READONLY, MDC_E_BITMAP },
	{ "bm-wb-16384", READONLY, MDC_E_BITMAP },
	{ "bm-uuid", READONLY, MDC_E_BITMAP },
	{ "bm-state-4", READONLY, MDC_E_BITMAP },
	{ "bm-magic-member1-only", READONLY, MDC_E_BITMAP },
	{ "bm-magic-member0-only", READONLY, MDC_E_BITMAP },
	{ "bm-badmagic-unclean", READONLY, MDC_E_BITMAP },
	/* the design: a policy, not a rule of the format. */
	{ "r5-degraded-clean", READONLY, MDC_E_DEGRADED },
	{ "r6-two-missing-clean", READONLY, MDC_E_DEGRADED },
	/* 7.2 items 3 and 5 */
	{ "bblog-2-entries", READONLY, MDC_E_BADBLOCKS },
	{ "bblog-shift-3", READONLY, MDC_E_BADBLOCKS },
	{ "bblog-all-members", READONLY, MDC_E_BADBLOCKS },
	{ "bblog-one-member-read", READONLY, MDC_E_BADBLOCKS },
	{ "f16-replacement-lone", READONLY, MDC_E_REPLACEMENT },
	{ "dup-role-one-replacement", READONLY, MDC_E_REPLACEMENT },
	{ "replacement-partial-alone", READONLY, MDC_E_REPLACEMENT },
	{ "f2-recovery-1000", READONLY, MDC_E_RECOVERY },
};

static struct t_kit *k;
static const char *cur;

/* Set a field on the members in the mask. */
static void
p32(unsigned mask, size_t off, uint32_t v)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		if (mask >> i & 1)
			mdc_put32(k->raw[i] + off, v);
}

static void
p64(unsigned mask, size_t off, uint64_t v)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		if (mask >> i & 1)
			mdc_put64(k->raw[i] + off, v);
}

static void
p16(unsigned mask, size_t off, uint32_t v)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		if (mask >> i & 1)
			mdc_put16(k->raw[i] + off, v);
}

/* Set feature bits on top of what is there. */
static void
feat(unsigned mask, uint32_t v)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		if (mask >> i & 1)
			mdc_put32(k->raw[i] + S1_FEATURES,
			    mdc_le32(k->raw[i] + S1_FEATURES) | v);
}

static void
bm32(unsigned mask, size_t off, uint32_t v)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		if (mask >> i & 1)
			mdc_put32(k->bitmap[i] + off, v);
}

/* 0.90 word */
static void
w(unsigned mask, unsigned word, uint32_t v)
{

	p32(mask, (size_t)word * 4, v);
}

/* Leave out members. */
static void
without(unsigned mask)
{
	unsigned i, n = 0;

	for (i = 0; i < k->nm; i++)
		if (!(mask >> i & 1))
			k->m[n++] = k->m[i];
	k->nm = n;
}

static void
base(int32_t level, uint32_t layout, uint32_t n)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V12;
	s.level = level;
	s.layout = layout;
	s.chunk = level == 1 ? 0 : 32;
	s.n = s.ndev = n;
	s.devsize = level == 1 ? 16384 : 8192;
	s.data_offset = 2048;
	s.data_size = s.size = s.devsize - 2048;
	s.events = 15;
	s.resync = MDC_INSYNC;
	s.bitmap = strncmp(cur, "bm-", 3) == 0 ||
	    strncmp(cur, "r5bm-", 5) == 0;
	t_build(k, &s);
}

static void
base0(const uint64_t *sizes)
{
	unsigned i;

	base(0, 2, 3);
	p64(ALL, S1_SIZE, 0);
	feat(ALL, MDC_F_RAID0_LAYOUT);
	for (i = 0; i < 3; i++) {
		p64(1U << i, S1_DATASIZE, sizes[i]);
		k->m[i].devsize = 2048 + sizes[i];
	}
}

static void
baseold(enum mdc_version v)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = v;
	s.level = 1;
	s.n = s.ndev = 2;
	s.devsize = 16384;
	s.size = 16256;
	s.data_size = 16352;
	s.events = 20;
	s.resync = MDC_INSYNC;
	t_build(k, &s);
}

#define	IS(s)		(strcmp(n, s) == 0)
#define	STARTS(s)	(strncmp(n, s, strlen(s)) == 0)
#define	ARG(s, b)	((uint32_t)strtoul(n + strlen(s), NULL, b))

static int
raid1(const char *n)
{

	if (STARTS("dup-role") || STARTS("replacement-partial") ||
	    STARTS("disagree") || STARTS("lag1-dirty") ||
	    IS("bblog-shift-3") || IS("bblog-all-members") ||
	    IS("bblog-one-member-read"))
		base(1, 0, 3);
	else
		base(1, 0, 2);

	if (IS("base") || IS("bm-base"))
		;
	else if (IS("bad-csum"))
		;				/* after the checksum */
	else if (STARTS("feature-bit-"))
		feat(2, (uint32_t)1 << ARG("feature-bit-", 10));
	else if (IS("pad12"))
		p32(2, S1_PAD0, 1);
	else if (IS("pad228"))
		p32(2, S1_PAD1, 1);
	else if (IS("pad255"))
		k->raw[1][255] = 1;
	else if (IS("super_offset-16"))
		p64(2, S1_SUPEROFF, 16);
	else if (IS("major-2"))
		p32(2, S1_MAJOR, 2);
	else if (IS("magic"))
		p32(2, S1_MAGIC, 0x12345678);
	else if (STARTS("max_dev-"))
		p32(2, S1_MAXDEV, ARG("max_dev-", 10));
	else if (IS("data_size-huge"))
		p64(2, S1_DATASIZE, (uint64_t)1 << 63);
	else if (STARTS("data_size-"))
		p64(2, S1_DATASIZE, ARG("data_size-", 10));
	else if (STARTS("data_offset-"))
		p64(2, S1_DATAOFF, ARG("data_offset-", 10));
	else if (IS("uuid"))
		p32(2, S1_UUID, 1);
	else if (IS("level"))
		p32(2, S1_LEVEL, 5);
	else if (IS("layout"))
		p32(2, S1_LAYOUT, 2);
	else if (IS("chunk"))
		p32(2, S1_CHUNK, 128);
	else if (IS("raid_disks-differ"))
		p32(2, S1_NROLES, 3);
	else if (IS("disagree-n"))
		p32(4, S1_NROLES, 4);
	else if (IS("name-differ"))
		p32(2, S1_NAME, 0x41414141);
	else if (IS("same-dev-number"))
		p32(2, S1_NUMBER, 0);
	else if (IS("same-device-uuid"))
		memcpy(k->raw[1] + S1_DEVUUID, k->raw[0] + S1_DEVUUID, 16);
	else if (IS("events-lag-1"))
		p64(2, S1_EVENTS, 14);
	else if (IS("events-lag-2"))
		p64(2, S1_EVENTS, 13);
	else if (IS("events-lag-1-of-dev0"))
		p64(1, S1_EVENTS, 14);
	else if (IS("lag-1-freshest-says-faulty")) {
		p64(2, S1_EVENTS, 14);
		p16(1, S1_ROLES + 2, MDC_ROLE_FAILED);
	} else if (IS("lag-0-other-says-faulty"))
		p16(1, S1_ROLES + 2, MDC_ROLE_FAILED);
	else if (IS("lag-0-self-says-faulty"))
		p16(2, S1_ROLES + 2, MDC_ROLE_FAILED);
	else if (STARTS("role-"))
		p16(2, S1_ROLES + 2, ARG("role-", 16));
	else if (IS("dev_number-out"))
		p32(2, S1_NUMBER, 200);
	else if (IS("resync-0-ro"))
		p64(ALL, S1_RESYNC, 0);
	else if (IS("resync-1000-ro"))
		p64(ALL, S1_RESYNC, 1000);
	else if (IS("resync-max-1-ro"))
		p64(ALL, S1_RESYNC, UINT64_MAX - 1);
	else if (IS("resync-differs"))
		p64(2, S1_RESYNC, 0);
	else if (IS("f4096-raid1"))
		feat(2, 4096);
	else if (IS("f1-no-offset"))
		feat(2, 1);
	else if (IS("f8-off0")) {
		feat(2, 8);
		p32(2, S1_BBOFF, 0);
	} else if (IS("f8-size9")) {
		feat(2, 8);
		p16(2, S1_BBSECS, 9);
	} else if (IS("f8-shift64")) {
		feat(2, 8);
		k->raw[1][S1_BBSHIFT] = 64;
	} else if (IS("bblog-2-entries")) {
		feat(2, 8);
		mdc_put64(k->badlog[1], (uint64_t)2148 << 10 | 8);
		mdc_put64(k->badlog[1] + 8, (uint64_t)2348 << 10 | 1);
	} else if (IS("bblog-present-but-bit-clear"))
		mdc_put64(k->badlog[1], (uint64_t)2148 << 10 | 8);
	else if (IS("bblog-shift-3")) {
		feat(2, 8);
		k->raw[1][S1_BBSHIFT] = 3;
		mdc_put64(k->badlog[1], (uint64_t)306 << 10 | 2);
	} else if (IS("bblog-all-members")) {
		feat(ALL, 8);
		mdc_put64(k->badlog[0], (uint64_t)2448 << 10 | 8);
		mdc_put64(k->badlog[1], (uint64_t)2448 << 10 | 8);
		mdc_put64(k->badlog[2], (uint64_t)2448 << 10 | 8);
	} else if (IS("bblog-one-member-read")) {
		feat(1, 8);
		mdc_put64(k->badlog[0], (uint64_t)2448 << 10 | 8);
	} else if (IS("f16-replacement-lone"))
		feat(2, 16);
	else if (IS("f2-recovery-1000")) {
		feat(2, 2);
		p64(2, S1_RECOVERY, 1000);
	} else if (IS("nofeat-recovery-1000"))
		p64(2, S1_RECOVERY, 1000);
	else if (IS("f32-alone") || IS("f64-new_offset-0") ||
	    IS("f128-alone") || IS("f256-no-bm") || IS("f512-raid1") ||
	    IS("f1024-raid1") || IS("f1025") || IS("f3072"))
		feat(2, ARG("f", 10));
	else if (STARTS("lbs-"))
		p32(ALL, S1_LBS, ARG("lbs-", 10));
	else if (IS("unclean-from-2048"))
		p64(ALL, S1_RESYNC, 2048);
	else if (STARTS("unclean-")) {
		p64(ALL, S1_RESYNC, 0);
		if (strstr(n, "writemostly") != NULL)
			k->raw[0][S1_FLAGS] = MDC_DF_WRITEMOSTLY;
	} else if (IS("bm-magic"))
		bm32(ALL, 0, 0);
	else if (IS("bm-magic-member1-only"))
		bm32(2, 0, 0);
	else if (IS("bm-magic-member0-only"))
		bm32(1, 0, 0);
	else if (STARTS("bm-version-"))
		bm32(ALL, 4, ARG("bm-version-", 10));
	else if (STARTS("bm-chunk-"))
		bm32(ALL, 52, ARG("bm-chunk-", 10));
	else if (IS("bm-sleep-0"))
		bm32(ALL, 56, 0);
	else if (IS("bm-wb-16384"))
		bm32(ALL, 60, 16384);
	else if (IS("bm-uuid"))
		bm32(ALL, 8, 1);
	else if (STARTS("bm-state-"))
		bm32(ALL, 48, ARG("bm-state-", 10));
	else if (IS("bm-syncsize-small"))
		bm32(ALL, 40, 1000);
	else if (IS("bm-unclean-bit20"))
		p64(ALL, S1_RESYNC, 0);
	else if (IS("bm-clean-bit20"))
		;
	else if (IS("bm-stale-clean-events+1"))
		p64(ALL, S1_EVENTS, 16);
	else if (STARTS("bm-stale-unclean-events+1")) {
		p64(ALL, S1_RESYNC, 0);
		if (strstr(n, "m1-only") != NULL)
			bm32(2, 24, 14);
		else
			p64(ALL, S1_EVENTS, 16);
	} else if (IS("bm-ahead-unclean")) {
		p64(ALL, S1_RESYNC, 0);
		bm32(ALL, 24, 16);
	} else if (IS("bm-stateflag2-unclean")) {
		p64(ALL, S1_RESYNC, 0);
		bm32(ALL, 48, 2);
	} else if (IS("bm-feature-dropped-unclean")) {
		p64(ALL, S1_RESYNC, 0);
		p32(ALL, S1_FEATURES, 0);
	} else if (IS("bm-badmagic-unclean")) {
		p64(ALL, S1_RESYNC, 0);
		bm32(ALL, 0, 0);
	} else if (IS("bm-member1-lag3"))
		p64(2, S1_EVENTS, 12);
	else if (IS("dup-role"))
		p16(2, S1_ROLES + 2, 0);
	else if (IS("dup-role-one-replacement")) {
		feat(4, 16);
		p16(ALL, S1_ROLES + 4, 1);
	} else if (IS("replacement-partial-alone"))
		feat(4, 18);
	else if (IS("disagree-ev-equal-resync-m0"))
		p64(4, S1_RESYNC, 0);
	else if (IS("disagree-ev-equal-resync-m2"))
		p64(4, S1_RESYNC, 0);
	else if (IS("lag1-dirty-reference-clean-old")) {
		p64(6, S1_EVENTS, 14);
		p64(1, S1_RESYNC, 0);
	} else
		return 0;
	return 1;
}

static int
parity(const char *n)
{

	if (STARTS("r6-"))
		base(6, 2, 5);
	else if (STARTS("r4-"))
		base(4, 0, 4);
	else
		base(5, 2, 4);

	if (IS("r5-base") || STARTS("r5-unclean-") || IS("r5bm-unclean-nobits"))
		p64(ALL, S1_RESYNC, IS("r5-base") ? MDC_INSYNC : 0);
	else if (IS("r5-degraded-clean"))
		without(4);
	else if (STARTS("r5-degraded-dirty") || IS("r5bm-degraded-dirty")) {
		p64(ALL, S1_RESYNC, 0);
		without(4);
	} else if (IS("r5-two-missing"))
		without(12);
	else if (STARTS("r5-layout-"))
		p32(ALL, S1_LAYOUT, ARG("r5-layout-", 10));
	else if (STARTS("r4-layout-"))
		p32(ALL, S1_LAYOUT, ARG("r4-layout-", 10));
	else if (STARTS("r6-layout-"))
		p32(ALL, S1_LAYOUT, ARG("r6-layout-", 10));
	else if (STARTS("r5-chunk-"))
		p32(ALL, S1_CHUNK, ARG("r5-chunk-", 10));
	else if (IS("r5-size-odd"))
		p64(ALL, S1_SIZE, 6100);
	else if (IS("r5-size-over"))
		p64(ALL, S1_SIZE, 6272);
	else if (IS("r5-dsize-under"))
		p64(ALL, S1_DATASIZE, 4096);
	else if (IS("r5-reshape-f4"))
		feat(ALL, 4);
	else if (STARTS("level-"))
		p32(ALL, S1_LEVEL,
		    (uint32_t)strtol(n + strlen("level-"), NULL, 10));
	else if (IS("r6-one-missing-dirty")) {
		p64(ALL, S1_RESYNC, 0);
		without(8);
	} else if (IS("r6-two-missing-clean"))
		without(12);
	else
		return 0;
	return 1;
}

static int
raid0(const char *n)
{
	static const uint64_t uneven[3] = { 6144, 8192, 10240 };
	static const uint64_t even[3] = { 6144, 6144, 6144 };
	static const uint64_t last[3] = { 6144, 6144, 10240 };

	base0(IS("r0-nofeature-even") ? even :
	    IS("r0-nofeature-lastzone1") ? last : uneven);
	if (STARTS("r0-nofeature"))
		p32(ALL, S1_FEATURES, 0);
	else if (IS("r0-base") || IS("r0-rw-start"))
		;
	else if (STARTS("r0-layout-"))
		p32(ALL, S1_LAYOUT, ARG("r0-layout-", 10));
	else if (STARTS("r0-chunk-"))
		p32(ALL, S1_CHUNK, ARG("r0-chunk-", 10));
	else if (IS("r0-missing"))
		without(4);
	else if (IS("r0-lag1") || IS("r0-lag2")) {
		p64(ALL, S1_EVENTS, 5);
		p64(2, S1_EVENTS, 5 - ARG("r0-lag", 10));
	} else if (IS("r0-dirty"))
		p64(ALL, S1_RESYNC, 0);
	else
		return 0;
	return 1;
}

static int
raid10(const char *n)
{
	unsigned near, far, dev, set;
	char kind;

	if (sscanf(n, "r10-%c%u-%u-set%u", &kind, &far, &dev, &set) == 4) {
		near = 1;
		base(10, near | far << 8 | (kind == 'o' ? 1U : 0) << 16 |
		    set << 17, dev);
		return 1;
	}
	base(10, 0x102, 4);
	if (STARTS("r10-layout-"))
		p32(ALL, S1_LAYOUT, ARG("r10-layout-", 16));
	else if (STARTS("r10-chunk-"))
		p32(ALL, S1_CHUNK, ARG("r10-chunk-", 10));
	else if (IS("r10-missing-0-2"))
		without(5);
	else if (IS("r10-missing-0-1"))
		without(3);
	else if (IS("r10-dirty-degraded") || STARTS("r10-unclean")) {
		p64(ALL, S1_RESYNC, 0);
		if (IS("r10-dirty-degraded"))
			without(1);
	} else
		return 0;
	return 1;
}

static int
old(const char *n)
{
	unsigned i;

	if (STARTS("v10-")) {
		baseold(MDC_V10);
		if (IS("v10-data-to-sb"))
			p64(ALL, S1_DATASIZE, 16368);
		else if (IS("v10-data-past-sb"))
			p64(2, S1_DATASIZE, 16369);
		else if (IS("v10-super_offset"))
			p64(2, S1_SUPEROFF, 16360);
		else
			return 0;
		return 1;
	}
	baseold(MDC_V090);
	if (IS("v90-base") || IS("v90-badcsum") || IS("v90-csum-folded") ||
	    IS("v90-other-endian"))
		;
	else if (IS("v90-lag1") || IS("v90-lag2"))
		w(2, S0_EVENTS, 20 - ARG("v90-lag", 10));
	else if (STARTS("v90-minor-"))
		w(ALL, S0_MINOR, ARG("v90-minor-", 10));
	else if (IS("v90-gvalid"))
		w(2, 4, 1);
	else if (IS("v90-patch"))
		w(2, 3, 1);
	else if (IS("v90-raid_disks-28"))
		w(ALL, S0_NROLES, 28);
	else if (IS("v90-ctime-differs"))
		w(2, S0_CTIME, 1);
	else if (IS("v90-nr_disks-differs"))
		w(2, S0_NDISKS, 3);
	else if (IS("v90-uuid"))
		w(2, S0_UUID1, 1);
	else if (IS("v90-chunk-differs"))
		w(2, S0_CHUNK, 65536);
	else if (IS("v90-dirty-ro"))
		w(ALL, S0_STATE, 0);
	else if (IS("v90-dirty-cp-ro") || IS("v90-dirty-cp-old-ro")) {
		w(ALL, S0_STATE, 0);
		w(ALL, S0_RESYNC, 1000);
		if (IS("v90-dirty-cp-old-ro"))
			w(ALL, S0_CPEVENTS, 19);
	} else if (IS("v90-true-dirty")) {
		w(ALL, S0_STATE, 0);
		for (i = 0; i < 3; i++)
			w(ALL, S0_CPEVENTS + i, 0);
	} else if (IS("v90-reserved-nonzero"))
		w(2, 50, 1);
	else if (IS("v90-size-over"))
		w(ALL, S0_SIZE, 8129);
	else
		return 0;
	return 1;
}

/* What was not to be seen by the checksum. */
static void
late(const char *n)
{
	uint8_t t, *r = k->raw[1];
	uint32_t v;
	unsigned i;

	if (IS("bad-csum"))
		r[S1_CHECKSUM]++;
	else if (IS("v90-badcsum"))
		r[S0_CHECKSUM * 4]++;
	else if (IS("v90-csum-folded")) {
		v = mdc_le32(r + S0_CHECKSUM * 4);
		v = (v & 0xffff) + (v >> 16);
		mdc_put32(r + S0_CHECKSUM * 4, (v & 0xffff) + (v >> 16));
	} else if (IS("v90-other-endian"))
		for (i = 0; i < MDC_SBSIZE; i += 4) {
			t = r[i];
			r[i] = r[i + 3];
			r[i + 3] = t;
			t = r[i + 1];
			r[i + 1] = r[i + 2];
			r[i + 2] = t;
		}
}

/* Roles that Linux had in sync, from "0:in_sync(0) 1:spare(none) ..." */
static uint32_t
insync(const char *s)
{
	uint32_t mask = 0;

	while ((s = strstr(s, ":in_sync")) != NULL) {
		s = strchr(s, '(') + 1;
		mask |= (uint32_t)1 << strtoul(s, NULL, 10);
	}
	return mask;
}

static void
compare(char **c)
{
	const struct mdc_array *a = &k->a;
	const char *n = c[0];
	const int linux = strcmp(c[2], "0") == 0;
	enum mdc_error e;
	uint64_t resync;
	uint32_t mask = 0;
	unsigned i;

	e = t_assemble(k);
	for (i = 0; i < sizeof(differs) / sizeof(differs[0]); i++)
		if (IS(differs[i].name))
			break;
	if (i == sizeof(differs) / sizeof(differs[0]))
		i = UINT32_MAX;

	if (i != UINT32_MAX && differs[i].how == REFUSE) {
		CHECK(linux && e == differs[i].why, "%s: %s", n,
		    mdc_strerror(e));
		return;
	}
	if (i != UINT32_MAX && differs[i].how == READONLY) {
		CHECK(e == MDC_OK && a->writev == differs[i].why, "%s: %s, %s",
		    n, mdc_strerror(e), mdc_strerror(a->writev));
		if (!linux || e != MDC_OK)
			return;
	} else {
		CHECK(linux == (e == MDC_OK), "%s: %s", n, mdc_strerror(e));
		CHECK(e == a->writev, "%s: %s", n, mdc_strerror(a->writev));
		if (e != MDC_OK || !linux)
			return;
	}
	if (i != UINT32_MAX && differs[i].how == DROP) {
		CHECK(k->m[1].state == MDC_M_REFUSED &&
		    k->m[1].refused == differs[i].why && a->missing == 1,
		    "%s: %s", n, mdc_strerror(k->m[1].refused));
		return;
	}

	CHECK(a->geom.sectors == strtoull(c[4], NULL, 10), "%s: %" PRIu64, n,
	    a->geom.sectors);
	if (a->geom.level > 0)
		CHECK(a->missing == strtoul(c[5], NULL, 10), "%s: %" PRIu32,
		    n, a->missing);
	for (i = 0; i < k->nm; i++)
		if (k->m[i].state == MDC_M_ACTIVE)
			mask |= (uint32_t)1 << k->m[i].role;
	CHECK(mask == insync(c[7]), "%s: 0x%" PRIx32, n, mask);

	/* While it is being written Linux moves the position. */
	if (strcmp(c[3], "readonly") != 0 || a->geom.level == 0)
		return;
	resync = strcmp(c[6], "none") == 0 ? MDC_INSYNC :
	    strtoull(c[6], NULL, 10);
	if (IS("disagree-ev-equal-resync-m0") || IS("v90-dirty-ro"))
		CHECK(a->resync < resync, "%s", n);
	else
		CHECK(a->resync == resync, "%s: %" PRIu64, n, a->resync);
}

int
main(int argc, char **argv)
{
	char line[2048], *c[9], *p;
	unsigned i, ncase = 0, nstrict = 0;
	FILE *fp;
	int known;

	k = t_alloc(1, sizeof(*k));
	if (argc != 2 || (fp = fopen(argv[1], "r")) == NULL)
		return 2;
	while (fgets(line, sizeof(line), fp) != NULL) {
		line[strcspn(line, "\n")] = '\0';
		for (i = 0, p = line; i < 9 && p != NULL; i++) {
			c[i] = p;
			if ((p = strchr(p, '\t')) != NULL)
				*p++ = '\0';
		}
		if (i < 8 || strcmp(c[0], "try") == 0)
			continue;
		cur = c[0];
		if (strncmp(cur, "r10-", 4) == 0)
			known = raid10(cur);
		else if (strncmp(cur, "r0-", 3) == 0)
			known = raid0(cur);
		else if (strncmp(cur, "v", 1) == 0)
			known = old(cur);
		else if (cur[0] == 'r' && cur[1] >= '4' && cur[1] <= '6')
			known = parity(cur);
		else if (strcmp(cur, "level") != 0 &&
		    strncmp(cur, "level-", 6) == 0)
			known = parity(cur);
		else
			known = raid1(cur);
		CHECK(known, "%s: not implemented", cur);
		if (!known)
			continue;
		for (i = 0; i < k->nm; i++)
			t_fix(k->m[i].raw, k->spec.version);
		late(cur);
		compare(c);
		ncase++;
	}
	fclose(fp);
	for (i = 0; i < sizeof(differs) / sizeof(differs[0]); i++)
		nstrict += differs[i].how != READONLY;
	printf("t_assembly: %u cases; stricter in %u, read-only in %u\n",
	    ncase, nstrict,
	    (unsigned)(sizeof(differs) / sizeof(differs[0])) - nstrict);
	CHECK(ncase >= 212, "cases are missing");
	return t_result("t_assembly");
}
