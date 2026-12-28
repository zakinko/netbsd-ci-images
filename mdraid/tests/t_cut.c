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
 * What a power cut leaves behind, the specification 3.3, 4.7 and 5.5: superblocks
 * of one array that do not say the same.  First tests/vectors/cut.tsv, states
 * that Linux has left, with the members given in every order, as the outcome
 * must not depend on it; then one made-up set of members for each rule.
 *
 * usage: t_cut vector-directory
 */

#include "t_lib.h"

#define	NCOL	10

static const char *vdir;

/* ---- States that Linux has left. ---- */

struct want {
	char	name[64];
	char	verdict[T_MAXDEV][32];
};

/* Is this what by_the_spec says? */
static int
asked(const struct mdc_member *m, const char *verdict)
{

	if (strcmp(verdict, "ok") == 0)
		return m->state == MDC_M_ACTIVE;
	if (strcmp(verdict, "stale") == 0)
		return m->state == MDC_M_REFUSED && m->refused == MDC_E_STALE;
	/* We do not rebuild, and must leave such a member alone. */
	if (strcmp(verdict, "rebuild") == 0)
		return m->state == MDC_M_SPARE && m->nowrite;
	return strncmp(verdict, "rebuild from ", 13) == 0 &&
	    m->state == MDC_M_RECOVERING &&
	    m->sb.recovery == strtoull(verdict + 13, NULL, 10);
}

static void
state(const struct want *w, unsigned nm)
{
	static struct t_kit k;
	char path[1024];
	unsigned first, i, j;
	int refused;

	for (first = 0; first < nm; first++) {
		memset(&k, 0, sizeof(k));
		k.nm = nm;
		k.spec.version = MDC_V12;
		for (j = 0; j < nm; j++) {
			i = (first + j) % nm;
			snprintf(path, sizeof(path), "%s/cut/%s.m%u.sb.bin",
			    vdir, w->name, i);
			CHECK(t_load(path, k.raw[j], MDC_SBSIZE) ==
			    MDC_SBSIZE, "%s", path);
			k.m[j].raw = k.raw[j];
			k.m[j].devsize = mdc_le64(k.raw[j] + S1_DATAOFF) +
			    mdc_le64(k.raw[j] + S1_DATASIZE);
		}
		(void)t_assemble(&k);
		for (j = 0; j < nm; j++) {
			i = (first + j) % nm;
			CHECK(asked(&k.m[j], w->verdict[i]),
			    "%s from %u, member %u: state %d, %s", w->name,
			    first, i, (int)k.m[j].state,
			    mdc_strerror(k.m[j].refused));
		}
		/* 7.1 item 10 */
		refused = k.a.geom.level == 6 && k.a.missing != 0 &&
		    k.a.resync != MDC_INSYNC;
		CHECK(k.a.readv == (refused ? MDC_E_DIRTYDEGRADED : MDC_OK),
		    "%s from %u: %s", w->name, first,
		    mdc_strerror(k.a.readv));
	}
}

static unsigned
states(void)
{
	char path[1024], line[1024], *c[NCOL];
	struct want w;
	unsigned nm = 0, n = 0;
	FILE *fp;

	memset(&w, 0, sizeof(w));
	snprintf(path, sizeof(path), "%s/cut.tsv", vdir);
	if ((fp = fopen(path, "r")) == NULL) {
		perror(path);
		exit(2);
	}
	while (fgets(line, sizeof(line), fp) != NULL) {
		if (t_split(line, c, NCOL) != NCOL ||
		    strcmp(c[0], "state") == 0)
			continue;
		if (nm != 0 && strcmp(c[0], w.name) != 0) {
			state(&w, nm);
			nm = 0;
			n++;
		}
		if (nm == T_MAXDEV)
			continue;
		snprintf(w.name, sizeof(w.name), "%s", c[0]);
		snprintf(w.verdict[nm++], sizeof(w.verdict[0]), "%s", c[9]);
	}
	fclose(fp);
	if (nm != 0) {
		state(&w, nm);
		n++;
	}
	return n;
}

/* ---- One set for each rule. ---- */

static struct t_kit kit;

static void
build(enum mdc_version v, int32_t level, unsigned n, unsigned ndev,
    uint64_t resync)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = v;
	s.level = level;
	s.layout = level == 5 ? 2 : 0;
	s.chunk = level == 5 ? 8 : 0;
	s.n = n;
	s.ndev = ndev;
	s.devsize = 16384;
	s.data_offset = v == MDC_V12 ? 2048 : 0;
	s.data_size = v == MDC_V12 ? 14336 : 16256;
	s.size = 14336;
	s.events = 100;
	s.resync = resync;
	s.bitmap = v == MDC_V12;
	t_build(&kit, &s);
}

static void
setevents(unsigned i, uint64_t events)
{
	uint8_t *raw = kit.raw[i];

	if (kit.spec.version == MDC_V090) {
		mdc_putword64(raw, MDC_ORDER_LE, S0_EVENTS, events);
		mdc_putword64(raw, MDC_ORDER_LE, S0_CPEVENTS, events);
	} else
		mdc_put64(raw + S1_EVENTS, events);
	t_fix(raw, kit.spec.version);
}

static void
setdirty(unsigned i)
{
	uint8_t *raw = kit.raw[i];

	if (kit.spec.version == MDC_V090) {
		mdc_putword(raw, MDC_ORDER_LE, S0_STATE, 0);
		mdc_putword64(raw, MDC_ORDER_LE, S0_CPEVENTS, 0);
		mdc_putword(raw, MDC_ORDER_LE, S0_RESYNC, 0);
	} else
		mdc_put64(raw + S1_RESYNC, 0);
	t_fix(raw, kit.spec.version);
}

static void
setrole(unsigned i, unsigned number, uint32_t role)
{

	mdc_put16(kit.raw[i] + S1_ROLES + number * 2, role);
	t_fix(kit.raw[i], MDC_V12);
}

/* 3.3: equal counts, and one way in which the tables may differ. */
static void
tables(void)
{
	static const struct {
		uint32_t	m0, m1, m2;	/* what they say about 1 */
		enum mdc_error	result;
	} t[] = {
		{ MDC_ROLE_FAILED, 1, 1, MDC_OK },
		{ MDC_ROLE_FAILED, 1, MDC_ROLE_FAILED, MDC_OK },
		{ 1, 1, MDC_ROLE_FAILED, MDC_OK },
		{ MDC_ROLE_SPARE, 1, 1, MDC_OK },
		/* Not said by member 1, or not about it alone. */
		{ MDC_ROLE_FAILED, MDC_ROLE_SPARE, 1, MDC_E_DISAGREE },
		{ MDC_ROLE_JOURNAL, 1, 1, MDC_E_DISAGREE },
		{ 0, 1, 1, MDC_E_DISAGREE },
		{ MDC_ROLE_FAILED, 0, 1, MDC_E_DISAGREE }
	};
	uint64_t sec;
	uint32_t n;
	unsigned i, j;

	for (i = 0; i < nitems(t); i++) {
		build(MDC_V12, 1, 3, 3, 0);
		setrole(0, 1, t[i].m0);
		setrole(1, 1, t[i].m1);
		setrole(2, 1, t[i].m2);
		/* So that no update is due because of the bitmap. */
		for (j = 0; j < 3; j++)
			mdc_put64(kit.bitmap[j] + 24, 99);
		CHECK(t_assemble(&kit) == t[i].result, "tables %u: %s", i,
		    mdc_strerror(kit.a.readv));
		if (t[i].result != MDC_OK)
			continue;
		CHECK(kit.a.missing == 0, "tables %u", i);
		/* The first update makes them equal. */
		CHECK(mdc_update_begin(&kit.a, MDC_EV_DIRTY, 0, 1) ==
		    MDC_OK && kit.a.rounds != 0, "tables %u", i);
		for (j = 0; j < 3; j++) {
			(void)mdc_update_fill(&kit.a, j, &sec, &n);
			CHECK(mdc_le16(kit.raw[j] + S1_ROLES + 2) == 1,
			    "tables %u, member %u", i, j);
		}
	}

	/* Another entry differs as well. */
	build(MDC_V12, 1, 3, 3, 0);
	setrole(0, 1, MDC_ROLE_FAILED);
	setrole(0, 5, MDC_ROLE_FAILED);
	CHECK(t_assemble(&kit) == MDC_E_DISAGREE, "%s",
	    mdc_strerror(kit.a.readv));

	/* The one it is about has not come, or has not got that update. */
	build(MDC_V12, 1, 3, 3, 0);
	setrole(0, 1, MDC_ROLE_FAILED);
	kit.m[1] = kit.m[2];
	kit.nm = 2;
	CHECK(t_assemble(&kit) == MDC_E_DISAGREE, "%s",
	    mdc_strerror(kit.a.readv));
	build(MDC_V12, 1, 3, 3, 0);
	setrole(0, 1, MDC_ROLE_FAILED);
	setevents(1, 99);
	CHECK(t_assemble(&kit) == MDC_E_DISAGREE, "%s",
	    mdc_strerror(kit.a.readv));
}

/* What do the disks say if the power goes now? */
static uint64_t
position(void)
{
	static struct t_kit after;
	unsigned i;

	after = kit;
	for (i = 0; i < after.nm; i++) {
		after.m[i].raw = after.raw[i];
		if (after.m[i].bitmap != NULL)
			after.m[i].bitmap = after.bitmap[i];
	}
	CHECK(t_assemble(&after) == MDC_OK, "%s",
	    mdc_strerror(after.a.readv));
	return after.a.resync;
}

/* 3.3: the reference is clean, and a member one behind is dirty. */
static void
cleaned(enum mdc_version v, int32_t level)
{
	uint64_t sec;
	uint32_t n;
	unsigned i;

	build(v, level, 3, 3, MDC_INSYNC);
	setevents(2, 99);
	setdirty(2);
	CHECK(t_assemble(&kit) == MDC_OK && kit.a.resync == 0,
	    "level %" PRId32 ": %s, %" PRIu64, level,
	    mdc_strerror(kit.a.readv), kit.a.resync);

	/* No update on the way may hide that. */
	CHECK(mdc_update_begin(&kit.a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    kit.a.rounds == 2, "%u rounds", kit.a.rounds);
	do {
		for (i = 0; i < kit.nm; i++)
			if (mdc_update_fill(&kit.a, i, &sec, &n))
				CHECK(position() == 0, "member %u", i);
	} while (mdc_update_done(&kit.a));

	/* Without the third member nobody could make the parity right. */
	build(v, level, 3, 3, MDC_INSYNC);
	setevents(1, 99);
	setdirty(1);
	kit.nm = 2;
	CHECK(t_assemble(&kit) == MDC_OK && kit.a.resync == MDC_INSYNC,
	    "level %" PRId32 ": %s, %" PRIu64, level,
	    mdc_strerror(kit.a.readv), kit.a.resync);
}

/* 5.5: the bitmap of any member may be ahead. */
static void
bitmaps(void)
{
	static const uint64_t behind[] = { 0, 1, 5 };
	unsigned i, spare;

	for (spare = 0; spare < 2; spare++) {
		for (i = 0; i < nitems(behind); i++) {
			build(MDC_V12, 1, spare ? 2 : 3, 3, 0);
			setevents(2, 100 - behind[i]);
			mdc_put64(kit.bitmap[2] + 24, 101);
			CHECK(t_assemble(&kit) == MDC_OK &&
			    kit.a.writev == MDC_OK, "%s",
			    mdc_strerror(kit.a.writev));
			CHECK(mdc_update_begin(&kit.a, MDC_EV_DIRTY, 0, 1) ==
			    MDC_OK, "bitmap");
			while (mdc_update_done(&kit.a))
				continue;
			CHECK(kit.a.events > 101, "%s %u behind: %" PRIu64,
			    spare ? "spare" : "member",
			    (unsigned)behind[i], kit.a.events);
		}
	}
	build(MDC_V12, 1, 2, 3, 0);
	mdc_put64(kit.bitmap[2] + 24, 103);
	CHECK(t_assemble(&kit) == MDC_OK && kit.a.writev == MDC_E_EVENTS,
	    "%s", mdc_strerror(kit.a.writev));
}

/*
 * 3.3, 5.5: a member that is being rebuilt, or that calls itself a spare while
 * others give it a role, must not get a higher event count from us.
 */
static void
rebuilt(void)
{
	uint64_t sec;
	uint32_t n;
	unsigned kind;
	uint8_t *raw = kit.raw[2];

	for (kind = 0; kind < 3; kind++) {
		build(MDC_V12, 1, 3, 3, MDC_INSYNC);
		if (kind != 0)			/* 2: both */
			setrole(2, 2, MDC_ROLE_SPARE);
		if (kind != 1)
			mdc_put32(raw + S1_FEATURES,
			    mdc_le32(raw + S1_FEATURES) | MDC_F_RECOVERY |
			    MDC_F_RECOVERY_BITMAP);
		t_fix(raw, MDC_V12);
		if (kind == 2) {
			setrole(0, 2, MDC_ROLE_SPARE);
			setrole(1, 2, MDC_ROLE_SPARE);
		}
		CHECK(t_assemble(&kit) == MDC_OK && kit.a.missing == 1 &&
		    kit.m[2].state != MDC_M_ACTIVE, "kind %u: %s", kind,
		    mdc_strerror(kit.a.readv));
		CHECK(kit.a.writev == (kind == 0 ? MDC_E_RECOVERY : MDC_OK),
		    "kind %u: %s", kind, mdc_strerror(kit.a.writev));
		if (kit.a.writev != MDC_OK)
			continue;
		CHECK(mdc_update_begin(&kit.a, MDC_EV_DIRTY, 0, 1) == MDC_OK,
		    "kind %u", kind);
		do
			CHECK(!mdc_update_fill(&kit.a, 2, &sec, &n),
			    "kind %u is updated", kind);
		while (mdc_update_done(&kit.a));
	}
}

int
main(int argc, char **argv)
{
	unsigned n;

	if (argc != 2)
		return 2;
	vdir = argv[1];
	n = states();
	CHECK(n >= 8, "%u states", n);
	tables();
	cleaned(MDC_V12, 1);
	cleaned(MDC_V12, 5);
	cleaned(MDC_V090, 5);
	bitmaps();
	rebuilt();
	printf("t_cut: %u states\n", n);
	return t_result("t_cut");
}
