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
 * Hostile superblocks.  The input is a header of 16 bytes and then, for each
 * member, a superblock, a bitmap superblock and the first 256 bytes of a bad
 * block log.  Whatever is accepted must keep to the members' data areas, map
 * there and back, and survive an update.
 *
 * With libFuzzer this is a target as it is.  Compiled with -DSTANDALONE it
 * mutates the superblocks given as arguments by itself:
 *
 *	fuzz [-s directory] count file ...
 *
 * With -s it only saves what it would have tried, for libFuzzer to start with.
 */

#include "t_lib.h"

#define	HEADER		16U
#define	LOGPART		256U
#define	PART		(MDC_SBSIZE + MDC_BMSBSIZE + LOGPART)
#define	MAXPART		4U
/* For RAID5: limits of the operations and requests that are tried. */
#define	OPROLES		8U
#define	OPSECS		16U
#define	REQSECS		200U

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static unsigned naccepted, nupdated, nraid5;

#define	MUST(c)	do {							\
	if (!(c)) {							\
		fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);	\
		abort();						\
	}								\
} while (0)

static uint64_t
pick(const uint8_t *p, unsigned i, uint64_t limit)
{

	if (i == 0)
		return 0;
	if (i == 1)
		return limit - 1;
	return (mdc_le64(p + 8) * (2 * i + 1) + (uint64_t)i * 0x9e3779b97f4a7c15)
	    % limit;
}

static void
geometry(const struct mdc_array *a, const uint8_t *p)
{
	const struct mdc_geom *g = &a->geom;
	const struct mdc_member *m;
	struct mdc_unmapped u;
	uint64_t s, sec, len;
	uint32_t c, r, i, j;

	MUST(g->sectors > 0 && g->sectors <= MDC_MAXSECTORS);
	for (j = 0; j < 12; j++) {
		s = pick(p, j, g->sectors);
		for (c = 0; c < mdc_ncopies(g) && c < 64; c++) {
			MUST(mdc_map(g, s, c, &r, &sec, &len) == MDC_OK);
			MUST(r < g->n && len > 0 && len <= g->sectors - s);
			MUST(mdc_unmap(g, r, sec, &u) == MDC_OK);
			MUST(u.kind == MDC_DATA && u.sector == s &&
			    u.copy == c);
			if (a->roles[r].member == MDC_NOMEMBER)
				continue;
			m = &a->members[a->roles[r].member];
			MUST(sec < m->sb.data_size &&
			    len <= m->sb.data_size - sec);
			sec += m->sb.data_offset;
			MUST(sec < m->devsize && len <= m->devsize - sec);
		}
		len = 0;
		if (mdc_read_map(a, s, 128, &i, &sec, &len) == MDC_OK) {
			m = &a->members[i];
			MUST(m->state == MDC_M_ACTIVE && len > 0 &&
			    len <= 128 && sec >= m->sb.data_offset &&
			    sec < m->devsize && len <= m->devsize - sec);
		}
		if (g->level >= 4 && g->level <= 6) {
			MUST(mdc_row_map(a, s, 128, &r, &sec, &sec, &len) ==
			    MDC_OK);
			MUST(mdc_map(g, s, 0, &c, &sec, NULL) == MDC_OK);
			MUST(c == r && len > 0 && len <= 128);
			for (r = 0; r < g->n && r < 16; r++) {
				if (mdc_role_map(a, r, sec, len, &i, &s) !=
				    MDC_OK)
					continue;
				m = &a->members[i];
				MUST(m->state == MDC_M_ACTIVE &&
				    s >= m->sb.data_offset &&
				    s < m->devsize && len <= m->devsize - s);
			}
		}
		r = (uint32_t)pick(p, j, g->n);
		if (a->roles[r].member == MDC_NOMEMBER)
			continue;
		s = pick(p, j, a->members[a->roles[r].member].sb.data_size);
		MUST(mdc_unmap(g, r, s, &u) == MDC_OK);
		if (u.kind == MDC_DATA) {
			MUST(mdc_map(g, u.sector, u.copy, &c, &sec, NULL) ==
			    MDC_OK && c == r && sec == s);
		} else if (u.kind != MDC_UNUSED && g->level == 6)
			(void)mdc_qexp(g, u.row, (r + 1) % g->n);
	}
}

static void
updates(struct t_kit *k, const uint8_t *p)
{
	static const enum mdc_event ev[] = { MDC_EV_DIRTY, MDC_EV_CLEAN,
	    MDC_EV_FAIL, MDC_EV_RESYNC };
	struct mdc_array *a = &k->a;
	uint64_t sec, events, arg;
	uint32_t i, n;
	unsigned j, rounds;
	enum mdc_event e;

	for (j = 0; j < 6; j++) {
		e = ev[p[8 + j] % 4];
		arg = e == MDC_EV_FAIL ? p[8 + j] >> 2U :
		    e == MDC_EV_RESYNC ? pick(p, j + 1, a->geom.sectors) : 0;
		events = a->events;
		if (mdc_update_begin(a, e, arg, 1) != MDC_OK)
			continue;
		for (rounds = 0; a->rounds != 0; rounds++) {
			MUST(rounds < 8);
			for (i = 0; i < k->nm; i++) {
				if (!mdc_update_fill(a, i, &sec, &n))
					continue;
				MUST(n >= 1 && n <= 8 &&
				    n <= k->m[i].devsize - sec);
				MUST(sec == k->m[i].sb.sector);
				/* What we write we must accept. */
				MUST(mdc_sb_decode(k->m[i].raw,
				    k->m[i].sb.version, k->m[i].devsize, 512,
				    MDC_ORDER_LE | MDC_ORDER_BE,
				    &k->m[i].sb) == MDC_OK);
				MUST(k->m[i].sb.events == a->events +
				    (a->catchup ? 0U : 1U));
			}
			(void)mdc_update_done(a);
		}
		MUST(a->events >= events);
		if (rounds != 0)
			nupdated++;
	}
	if (a->broken)
		return;
	/* And together they must still be an array. */
	for (i = 0; i < k->nm; i++)
		if (k->m[i].state != MDC_M_ACTIVE &&
		    k->m[i].state != MDC_M_SPARE)
			k->m[i].why = MDC_E_STALE;
	(void)mdc_assemble(a, k->m, k->nm, k->roles, MDC_MAXDEV);
	/* A resync may be left behind by a failure. */
	if (a->readv != MDC_OK && a->readv != MDC_E_DIRTYDEGRADED) {
		for (i = 0; i < k->nm; i++)
			fprintf(stderr, "member %" PRIu32 " state %d role %"
			    PRIu32 " number %" PRIu32 " events %" PRIu64
			    " %s\n", i, (int)k->m[i].state, k->m[i].sb.role,
			    k->m[i].sb.number, k->m[i].sb.events,
			    mdc_strerror(k->m[i].why));
		fprintf(stderr, "after an update: %s\n",
		    mdc_strerror(a->readv));
		abort();
	}
}

/*
 * Go through one operation on RAID5.  Transfers fail as p says; what is left
 * to check is that each stays in the member's data area, that a write is not
 * asked for on an array that must not be written, and that it ends.
 */
static void
operation(struct t_kit *k, struct mdc_r5op *op, const uint8_t *p)
{
	struct mdc_array *a = &k->a;
	const struct mdc_member *m;
	enum mdc_r5next next;
	enum mdc_error e;
	uint32_t r, i;
	uint64_t sec;
	unsigned steps, io = 0;

	MUST(op->len > 0 && op->len <= OPSECS && op->msec < a->size &&
	    op->len <= a->size - op->msec);
	for (steps = 0; (next = mdc_raid5_step(a, op)) != MDC_R5_DONE;
	    steps++) {
		MUST(steps < 8 * MAXPART + 8);
		if (next == MDC_R5_FAIL) {
			MUST(op->bad < a->geom.n && a->writev == MDC_OK);
			i = a->roles[op->bad].member;
			MUST(i != MDC_NOMEMBER);
			e = mdc_update_begin(a, MDC_EV_FAIL, i, 1);
			MUST(e == MDC_OK || e == MDC_E_BROKEN ||
			    e == MDC_E_EVENTS);
			while (a->rounds != 0)
				(void)mdc_update_done(a);
			continue;
		}
		for (r = 0; r < a->geom.n; r++) {
			if (op->roles[r].todo == MDC_R5_NOTHING)
				continue;
			MUST(op->roles[r].todo == MDC_R5_GET ||
			    a->writev == MDC_OK);
			e = mdc_role_map(a, r, op->msec, op->len, &i, &sec);
			op->roles[r].failed = e != MDC_OK ||
			    p[8 + (io & 7)] >> (io >> 3 & 7) & 1;
			io++;
			if (e != MDC_OK)
				continue;
			m = &a->members[i];
			MUST(m->state == MDC_M_ACTIVE &&
			    sec >= m->sb.data_offset &&
			    op->len <= m->sb.data_size &&
			    sec - m->sb.data_offset <=
			    m->sb.data_size - op->len &&
			    sec < m->devsize && op->len <= m->devsize - sec);
			if (op->roles[r].todo == MDC_R5_GET)
				memset(op->roles[r].buf, (int)r,
				    (size_t)op->len * MDC_SECTOR);
		}
	}
}

/* Requests on whatever geometry has been accepted. */
static void
raid5(struct t_kit *k, const uint8_t *p)
{
	static uint8_t buf[OPROLES][OPSECS * MDC_SECTOR];
	static uint8_t data[REQSECS * MDC_SECTOR];
	struct mdc_array *a = &k->a;
	struct mdc_r5role roles[OPROLES];
	struct mdc_r5op op;
	struct mdc_r5req rq;
	enum mdc_error e;
	uint64_t sector, len, sum;
	unsigned i, n;

	if (a->geom.n > OPROLES)
		return;
	memset(&op, 0, sizeof(op));
	memset(roles, 0, sizeof(roles));
	op.roles = roles;
	for (i = 0; i < OPROLES; i++)
		roles[i].buf = buf[i];
	for (n = 0; n < 6; n++) {
		sector = pick(p, n, a->geom.sectors);
		len = 1 + p[8 + n] % REQSECS;
		if (len > a->geom.sectors - sector)
			len = a->geom.sectors - sector;
		e = mdc_raid5_request(a, &rq, n & 1 ? MDC_R5_WRITE :
		    MDC_R5_READ, sector, len, data);
		if (e != MDC_OK) {
			MUST((n & 1) && e == a->writev);
			continue;
		}
		for (sum = 0; mdc_raid5_cut(a, &rq, OPSECS, &op);) {
			for (i = 0; i < a->geom.n; i++)
				if (roles[i].user != NULL) {
					MUST(roles[i].user >= data &&
					    roles[i].user <= data +
					    (len - op.len) * MDC_SECTOR);
					sum += op.len;
				}
			operation(k, &op, p);
		}
		MUST(sum == len);
		a->scan = sector;
		if (mdc_raid5_resync(a, OPSECS, &op))
			operation(k, &op, p);
	}
	MUST(mdc_raid5_request(a, &rq, MDC_R5_READ, a->geom.sectors, 1,
	    data) == MDC_E_RANGE);
	MUST(mdc_raid5_request(a, &rq, MDC_R5_READ, 1, UINT64_MAX, data) ==
	    MDC_E_RANGE);
	nraid5++;
}

int
LLVMFuzzerTestOneInput(const uint8_t *p, size_t size)
{
	static struct t_kit *k;
	const uint8_t *q;
	enum mdc_version v;
	unsigned i, orders;

	if (k == NULL)
		k = t_alloc(1, sizeof(*k));
	if (size < HEADER + PART)
		return 0;
	/*
	 * Of the header: version, options, then the size of the devices in
	 * units of 8 sectors, then what to do.
	 */
	v = (enum mdc_version)(p[0] % MDC_NVERSIONS);
	orders = p[1] & 2 ? MDC_ORDER_LE | MDC_ORDER_BE : MDC_ORDER_LE;
	k->nm = (unsigned)((size - HEADER) / PART);
	if (k->nm > MAXPART)
		k->nm = MAXPART;
	for (i = 0; i < k->nm; i++) {
		q = p + HEADER + i * PART;
		memset(&k->m[i], 0, sizeof(k->m[i]));
		k->m[i].raw = k->raw[i];
		memcpy(k->raw[i], q, MDC_SBSIZE);
		memcpy(k->bitmap[i], q + MDC_SBSIZE, MDC_BMSBSIZE);
		memset(k->badlog[i], 0xff, MDC_BBSIZE);
		memcpy(k->badlog[i], q + MDC_SBSIZE + MDC_BMSBSIZE, LOGPART);
		if (!(p[1] & 1))
			t_fix(k->raw[i], v);
		if (!(p[1] & 4))
			k->m[i].bitmap = k->bitmap[i];
		if (!(p[1] & 8))
			k->m[i].badlog = k->badlog[i];
		k->m[i].devsize = (uint64_t)mdc_le32(p + 4) * 8;
		if (p[1] & 16)
			k->m[i].devsize <<= 22;
		k->m[i].why = mdc_sb_decode(k->raw[i], v, k->m[i].devsize,
		    p[1] & 32 ? 4096 : 512, orders, &k->m[i].sb);
	}
	if (mdc_assemble(&k->a, k->m, k->nm, k->roles,
	    p[1] & 64 ? 4 : MDC_MAXDEV) != MDC_OK)
		return 0;
	naccepted++;
	geometry(&k->a, p);
	(void)mdc_resync_source(&k->a);
	if (p[2] & 1)
		mdc_allow_degraded(&k->a);
	if (k->a.geom.level == 5 && (p[2] & 2))
		raid5(k, p);
	else if (k->a.writev == MDC_OK)
		updates(k, p);
	return 0;
}

#ifdef STANDALONE
/* Where the fields of a 1.x superblock are, and how wide. */
static const struct {
	uint16_t	off, len;
} fields[] = {
	{ 0, 4 }, { 4, 4 }, { 8, 4 }, { 12, 4 }, { 16, 16 }, { 64, 8 },
	{ 72, 4 }, { 76, 4 }, { 80, 8 }, { 88, 4 }, { 92, 4 }, { 96, 4 },
	{ 100, 4 }, { 124, 4 }, { 128, 8 }, { 136, 8 }, { 144, 8 },
	{ 152, 8 }, { 160, 4 }, { 184, 1 }, { 185, 1 }, { 186, 2 },
	{ 188, 4 }, { 200, 8 }, { 208, 8 }, { 220, 4 }, { 224, 4 },
	{ 256, 2 }, { 258, 2 }, { 260, 2 }, { 262, 2 },
	/* The bitmap and the log. */
	{ 4096, 4 }, { 4100, 4 }, { 4120, 8 }, { 4136, 8 }, { 4144, 4 },
	{ 4148, 4 }, { 4152, 4 }, { 4160, 4 }, { 4352, 8 }, { 4360, 8 }
};

static uint64_t
value(uint64_t old)
{
	static const uint64_t odd[] = { 0, 1, 2, 3, 4, 5, 6, 8, 10, 16, 27,
	    28, 90, 91, 128, 512, 1024, 1920, 1921, 0xfffd, 0xfffe, 0xffff,
	    0x7fffffff, 0x80000000, 0xffffffff, UINT64_C(1) << 53,
	    UINT64_C(1) << 54, UINT64_C(1) << 63, UINT64_MAX - 1,
	    UINT64_MAX };

	switch (t_rand() % 5) {
	case 0:
		return odd[t_rand() % (sizeof(odd) / sizeof(odd[0]))];
	case 1:
		return old + 1;
	case 2:
		return old - 1;
	case 3:
		return old ^ (uint64_t)1 << t_rand() % 64;
	default:
		return ((uint64_t)t_rand() << 32 | t_rand()) >> t_rand() % 64;
	}
}

static void
mutate(uint8_t *in, unsigned nm, int old)
{
	uint8_t *part, tmp[8];
	uint64_t v;
	unsigned n, i, f, off, len;
	int all;

	for (n = t_rand() % 4; n > 0; n--) {
		if (old && t_rand() % 4 != 0) {
			off = (t_rand() % 2 ? t_rand() % 68 : t_rand() % 2 ?
			    128 + t_rand() % 160 : 992 + t_rand() % 5) * 4;
			len = 4;
		} else {
			f = t_rand() % (sizeof(fields) / sizeof(fields[0]));
			off = fields[f].off;
			len = fields[f].len;
		}
		if (len > 8)
			len = 8;
		/* A lie all members agree on gets further. */
		all = t_rand() % 2;
		i = t_rand() % nm;
		part = in + HEADER + i * PART + off;
		memset(tmp, 0, sizeof(tmp));
		memcpy(tmp, part, len);
		v = value(mdc_le64(tmp));
		mdc_put64(tmp, v);
		for (i = 0; i < nm; i++)
			if (all || in + HEADER + i * PART + off == part)
				memcpy(in + HEADER + i * PART + off, tmp,
				    len);
	}
}

static void
save(const char *dir, unsigned long n, const uint8_t *in, size_t size)
{
	char name[1024];
	FILE *f;

	snprintf(name, sizeof(name), "%s/%lu", dir, n);
	if ((f = fopen(name, "wb")) == NULL ||
	    fwrite(in, 1, size, f) != size || fclose(f) != 0) {
		perror(name);
		exit(1);
	}
}

/* Files come in the order of an array's members: name.m0, name.m1, ... */
int
main(int argc, char **argv)
{
	const size_t size = HEADER + MAXPART * PART;
	uint8_t *in = t_alloc(1, size), *seed;
	unsigned long n, count;
	unsigned nm, i, f, nf;
	uint32_t ds, major;
	const char *dir = NULL;
	int old;

	if (argc > 3 && strcmp(argv[1], "-s") == 0) {
		dir = argv[2];
		argc -= 2;
		argv += 2;
	}
	if (argc < 3)
		return 2;
	count = strtoul(argv[1], NULL, 10);
	nf = (unsigned)argc - 2;
	seed = t_alloc(nf, PART);
	for (f = 0; f < nf; f++) {
		if (t_load(argv[f + 2], seed + f * PART, MDC_SBSIZE) !=
		    MDC_SBSIZE)
			return 2;
		mdc_put32(seed + f * PART + 4096, 0x6d746962);
		mdc_put32(seed + f * PART + 4100, 4);
		memcpy(seed + f * PART + 4104, seed + f * PART + 16, 16);
		memcpy(seed + f * PART + 4120, seed + f * PART + 200, 8);
		mdc_put32(seed + f * PART + 4148, 65536);
		mdc_put32(seed + f * PART + 4152, 5);
		memset(seed + f * PART + 4352, 0xff, LOGPART);
	}
	for (n = 0; n < count; n++) {
		memset(in, 0, size);
		f = t_rand() % nf;
		while (f > 0 && memcmp(seed + (f - 1) * PART + 16,
		    seed + f * PART + 16, 16) == 0 && t_rand() % 4 != 0 &&
		    argv[f + 2][strlen(argv[f + 2]) - 8] != '0')
			f--;
		nm = 1 + t_rand() % MAXPART;
		if (nm > nf - f)
			nm = nf - f;
		for (i = 0; i < nm; i++)
			memcpy(in + HEADER + i * PART, seed + (f + i) * PART,
			    PART);
		major = mdc_le32(in + HEADER + 4);
		old = major == 0;
		ds = old ? 2048 : (uint32_t)((mdc_le64(in + HEADER + 128) +
		    mdc_le64(in + HEADER + 136)) / 8);
		in[0] = old ? MDC_V090 :
		    mdc_le64(in + HEADER + 144) == 8 ? MDC_V12 : MDC_V10;
		if (!old && in[0] == MDC_V10)
			ds = (uint32_t)(mdc_le64(in + HEADER + 144) / 8 + 2);
		if (t_rand() % 4 == 0)
			in[1] = (uint8_t)(t_rand() & 0xfe);
		in[2] = (uint8_t)(t_rand() & 0xff);
		mdc_put32(in + 4, t_rand() % 16 == 0 ? t_rand() : ds);
		mdc_put64(in + 8, (uint64_t)t_rand() << 32 | t_rand());
		mutate(in, nm, old);
		if (dir != NULL)
			save(dir, n, in, HEADER + nm * PART);
		else
			(void)LLVMFuzzerTestOneInput(in, HEADER + nm * PART);
	}
	free(seed);
	free(in);
	if (dir != NULL)
		return 0;
	printf("fuzz: %lu inputs, %u assembled, %u updates, "
	    "%u times RAID5\n", count, naccepted, nupdated, nraid5);
	return naccepted == 0 || nupdated == 0 || nraid5 == 0;
}
#endif /* STANDALONE */
