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

/* Things that need no vectors: arithmetic, byte order, tables, round trips. */

#include "t_lib.h"

/* Examples of 1.1. */
static void
positions(void)
{
	static const struct {
		enum mdc_version v;
		uint64_t	size, pos;
		enum mdc_error	e;
	} t[] = {
		{ MDC_V10, 16384, 16368, MDC_OK },
		{ MDC_V10, 12345, 12328, MDC_OK },
		{ MDC_V090, 16384, 16256, MDC_OK },
		{ MDC_V090, 12345, 12160, MDC_OK },
		{ MDC_V11, 8, 0, MDC_OK },
		{ MDC_V11, 7, 0, MDC_E_SMALL },
		{ MDC_V12, 16, 8, MDC_OK },
		{ MDC_V12, 15, 8, MDC_E_SMALL },
		{ MDC_V10, 15, 0, MDC_E_SMALL },
		{ MDC_V090, 255, 0, MDC_E_SMALL },
		{ MDC_V11, UINT64_MAX, 0, MDC_E_BIG },
		{ MDC_V10, MDC_MAXSECTORS + 1, 0, MDC_E_BIG },
	};
	uint64_t pos;
	size_t i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		pos = 0;
		CHECK(mdc_sb_position(t[i].v, t[i].size, &pos) == t[i].e,
		    "%zu", i);
		if (t[i].e == MDC_OK)
			CHECK(pos == t[i].pos, "%zu: %" PRIu64, i, pos);
	}
	for (i = 0; i < MDC_NERRORS; i++)
		CHECK(mdc_strerror((enum mdc_error)i) != NULL, "%zu", i);
}

static void
swapwords(uint8_t *r)
{
	unsigned i;
	uint32_t v;

	for (i = 0; i < S0_WORDS; i++) {
		v = mdc_word(r, MDC_ORDER_LE, i);
		mdc_putword(r, MDC_ORDER_BE, i, v);
	}
	/* The counts are 64-bit numbers of the host. */
	for (i = S0_EVENTS; i <= S0_CPEVENTS; i += 2) {
		v = mdc_word(r, MDC_ORDER_BE, i);
		mdc_putword(r, MDC_ORDER_BE, i,
		    mdc_word(r, MDC_ORDER_BE, i + 1));
		mdc_putword(r, MDC_ORDER_BE, i + 1, v);
	}
}

/* 0.90 as a big-endian machine writes it, 1.5. */
static void
bigendian(struct t_kit *k)
{
	struct t_spec s;
	struct mdc_sb le, be;
	uint64_t sec;
	uint32_t n;
	unsigned i;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V090;
	s.level = 5;
	s.layout = 2;
	s.chunk = 128;
	s.n = s.ndev = 3;
	s.devsize = 16384;
	s.size = 16256;
	s.events = ((uint64_t)3 << 32) + 77;
	s.resync = 4096;
	t_build(k, &s);
	t_decode(k);
	le = k->m[1].sb;
	for (i = 0; i < 3; i++)
		swapwords(k->raw[i]);

	CHECK(mdc_sb_decode(k->raw[1], MDC_V090, 16384, 512, MDC_ORDER_LE,
	    &be) == MDC_E_ORDER, "order");
	CHECK(mdc_sb_decode(k->raw[1], MDC_V090, 16384, 512, MDC_ORDER_BE,
	    &be) == MDC_OK, "order");
	CHECK(be.events == le.events && be.resync == 4096 &&
	    be.checksum == le.checksum && be.size == le.size &&
	    be.chunk == le.chunk && be.role == 1 && be.level == 5,
	    "fields");

	/* An update keeps the order. */
	for (i = 0; i < 3; i++)
		k->m[i].why = mdc_sb_decode(k->raw[i], MDC_V090, 16384, 512,
		    MDC_ORDER_BE, &k->m[i].sb);
	CHECK(mdc_assemble(&k->a, k->m, 3, k->roles, MDC_MAXDEV) == MDC_OK,
	    "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    k->a.rounds == 1, "%u", k->a.rounds);
	CHECK(mdc_update_fill(&k->a, 1, &sec, &n) == 1 && sec == 16256 &&
	    n == 8, "fill");
	CHECK(mdc_sb_decode(k->raw[1], MDC_V090, 16384, 512, MDC_ORDER_BE,
	    &be) == MDC_OK && be.events == le.events + 1 && be.resync == 0,
	    "update");
}

/* The table of examples in 6.4, for the layouts there is no image of too. */
static void
examples(void)
{
	static const struct {
		uint32_t	layout, n, r;
		const char	*want;
	} t[] = {
		{ 0x102, 3, 8, "0:0 1:0 / 2:0 0:1 / 1:1 2:1 / 0:2 1:2 / "
		    "2:2 0:3 / 1:3 2:3" },
		{ 0x103, 5, 8, "0:0 1:0 2:0 / 3:0 4:0 0:1 / 1:1 2:1 3:1 / "
		    "4:1 0:2 1:2 / 2:2 3:2 4:2" },
		{ 0x201, 4, 8, "0:0 1:4 / 1:0 2:4 / 2:0 3:4 / 3:0 0:4 / "
		    "0:1 1:5 / 1:1 2:5" },
		{ 0x40201, 5, 8, "0:0 1:4 / 1:0 0:4 / 2:0 3:4 / 3:0 4:4 / "
		    "4:0 2:4 / 0:1 1:5" },
		{ 0x10201, 4, 8, "0:0 1:1 / 1:0 2:1 / 2:0 3:1 / 3:0 0:1 / "
		    "0:2 1:3 / 1:2 2:3" },
		{ 0x10301, 4, 9, "0:0 1:1 2:2 / 1:0 2:1 3:2 / 2:0 3:1 0:2 / "
		    "3:0 0:1 1:2 / 0:3 1:4 2:5" },
	};
	struct mdc_geom g;
	char got[256];
	uint64_t sec, k;
	uint32_t c, r;
	size_t i, l;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		CHECK(mdc_geom_init(&g, 10, t[i].layout, 8, t[i].n,
		    t[i].r * 8, 0, NULL) == MDC_OK, "%zu", i);
		for (l = 0, k = 0; l < strlen(t[i].want); k++) {
			if (k != 0)
				l += (size_t)snprintf(got + l,
				    sizeof(got) - l, " / ");
			for (c = 0; c < mdc_ncopies(&g); c++) {
				if (mdc_map(&g, k * 8, c, &r, &sec, NULL))
					abort();
				l += (size_t)snprintf(got + l,
				    sizeof(got) - l, "%s%" PRIu32 ":%" PRIu64,
				    c ? " " : "", r, sec / 8);
			}
		}
		CHECK(strcmp(got, t[i].want) == 0, "%s", got);
	}
}

static uint8_t
gfmul(uint8_t a, uint8_t b)
{
	uint8_t r = 0;

	for (; b != 0; b = b >> 1) {
		if (b & 1)
			r = (uint8_t)(r ^ a);
		a = (uint8_t)((a << 1 & 0xff) ^ (a & 0x80 ? 0x1d : 0));
	}
	return r;
}

static uint8_t
gfpow(uint32_t e)
{
	uint8_t r = 1;

	while (e-- > 0)
		r = gfmul(r, 2);
	return r;
}

/* Could two lost data chunks be told apart by their exponents? */
static void
exponents(const struct mdc_geom *g)
{
	uint8_t seen[256];
	uint64_t row;
	uint32_t p, q, r, e;

	for (row = 0; row < g->rows && row < 2 * g->n; row++) {
		memset(seen, 0, sizeof(seen));
		mdc_parity(g, row, &p, &q);
		CHECK(p != q && p < g->n && q < g->n, "P %" PRIu32, p);
		for (r = 0; r < g->n; r++) {
			if (r == p || r == q)
				continue;
			e = mdc_qexp(g, row, r);
			CHECK(e < g->n && !seen[gfpow(e)], "layout %" PRIu32
			    " row %" PRIu64 " role %" PRIu32, g->layout, row,
			    r);
			seen[gfpow(e)] = 1;
		}
	}
}

/* Any geometry: there and back, on random sectors and at both ends. */
static void
roundtrip(struct mdc_role *roles, unsigned *made)
{
	static const int32_t levels[] = { -1, 0, 1, 4, 5, 6, 10 };
	struct mdc_geom g;
	struct mdc_unmapped u;
	enum mdc_error e;
	uint64_t s, sec, len, size, limit;
	uint32_t c, r, n, chunk, layout, i, first, last, j;
	int32_t level = levels[t_rand() % 7];

	n = 1 + t_rand() % (t_rand() % 8 == 0 ? 200 : 12);
	chunk = (uint32_t)8 << t_rand() % 12;
	size = ((uint64_t)t_rand() << 16 | t_rand()) >> t_rand() % 46;
	layout = t_rand() % 21;
	if (level == 0)
		chunk = 1 + t_rand() % 300;
	if (level == 1)
		layout = 0;
	if (level == 0)
		layout = 1 + t_rand() % 2;
	if (level == 10)
		layout = (1 + t_rand() % 3) | (1 + t_rand() % 4) << 8 |
		    (t_rand() % 6) << 16;
	for (i = 0; i < n; i++)
		roles[i].size = (t_rand() % 3 == 0 ? size : size >> 1) +
		    t_rand() % 4 * chunk;
	e = mdc_geom_init(&g, level, layout, chunk, n, size, 1, roles);
	if (e != MDC_OK)
		return;
	(*made)++;
	if (level == 6 && n < 200)
		exponents(&g);

	for (i = 0; i < 40; i++) {
		s = i == 0 ? 0 : i == 1 ? g.sectors - 1 :
		    ((uint64_t)t_rand() << 32 | t_rand()) % g.sectors;
		for (c = 0; c < mdc_ncopies(&g); c++) {
			CHECK(mdc_map(&g, s, c, &r, &sec, &len) == MDC_OK &&
			    r < n && len > 0 && len <= g.sectors - s, "map");
			limit = level <= 0 ? roles[r].size : size;
			CHECK(sec < limit && len <= limit - sec,
			    "level %" PRId32 " layout 0x%" PRIx32 " n %"
			    PRIu32 ": %" PRIu64 " + %" PRIu64 " > %" PRIu64,
			    level, layout, n, sec, len, limit);
			for (j = 0; j < 2; j++) {
				uint64_t o = j == 0 ? 0 : len - 1;

				CHECK(mdc_unmap(&g, r, sec + o, &u) ==
				    MDC_OK && u.kind == MDC_DATA &&
				    u.sector == s + o && u.copy == c,
				    "level %" PRId32 " layout 0x%" PRIx32
				    " n %" PRIu32 " sector %" PRIu64
				    " copy %" PRIu32, level, layout, n, s, c);
			}
		}
		CHECK(mdc_map(&g, g.sectors, 0, &r, &sec, &len) ==
		    MDC_E_RANGE, "end");
	}

	/* From the members: data must map back to the same place. */
	for (i = 0; i < 40; i++) {
		r = t_rand() % n;
		limit = level <= 0 ? roles[r].size : size;
		s = ((uint64_t)t_rand() << 32 | t_rand()) % limit;
		CHECK(mdc_unmap(&g, r, s, &u) == MDC_OK, "unmap");
		if (u.kind != MDC_DATA)
			continue;
		CHECK(mdc_map(&g, u.sector, u.copy, &first, &sec, NULL) ==
		    MDC_OK && first == r && sec == s, "level %" PRId32
		    " layout 0x%" PRIx32 " n %" PRIu32 " %" PRIu32 ":%"
		    PRIu64, level, layout, n, r, s);
	}
	last = n;
	CHECK(mdc_unmap(&g, last, 0, &u) == MDC_E_RANGE, "role");
}

/* Sizes that only 64 bits hold, or not even those. */
static void
large(struct mdc_role *roles)
{
	struct mdc_geom g;
	uint64_t sec, len;
	uint32_t r, i;

	/* 24 members of 30 TB, RAID6. */
	CHECK(mdc_geom_init(&g, 6, 2, 1024, 24, (uint64_t)58593750 * 1024, 0,
	    NULL) == MDC_OK && g.sectors == (uint64_t)58593750 * 1024 * 22,
	    "raid6");
	CHECK(mdc_map(&g, g.sectors - 1, 0, &r, &sec, &len) == MDC_OK &&
	    sec == (uint64_t)58593750 * 1024 - 1 && len == 1, "raid6");
	CHECK(mdc_geom_init(&g, 6, 2, 1024, 1920, MDC_MAXSECTORS, 0, NULL) ==
	    MDC_E_SIZE, "raid6 too large");
	CHECK(mdc_geom_init(&g, 5, 2, 1024, 4, UINT64_MAX, 0, NULL) ==
	    MDC_E_SIZE, "raid5 too large");
	CHECK(mdc_geom_init(&g, 10, 0x102, 8, 1920, MDC_MAXSECTORS, 0,
	    NULL) == MDC_E_SIZE, "raid10 too large");
	for (i = 0; i < 1920; i++)
		roles[i].size = MDC_MAXSECTORS;
	CHECK(mdc_geom_init(&g, 0, 2, 8, 1920, 0, 1, roles) == MDC_E_SIZE,
	    "raid0 too large");
	CHECK(mdc_geom_init(&g, -1, 0, 0, 1920, 0, 0, roles) == MDC_E_SIZE,
	    "linear too large");
	CHECK(mdc_geom_init(&g, 10, 0x1010, 8, 1920, 1 << 20, 0, NULL) ==
	    MDC_E_LAYOUT, "copies");
	/* A chunk of which little is left after the rounding of 6.2. */
	for (i = 0; i < 2; i++)
		roles[i].size = UINT64_C(0x80000001);
	CHECK(mdc_geom_init(&g, 0, 2, 0x80000001U, 2, 0, 1, roles) ==
	    MDC_OK && g.sectors == 2, "%" PRIu64, g.sectors);
}

/* Entries of the bad block log that make sums overflow, 5.6. */
static void
badlog(void)
{
	uint8_t log[MDC_BBSIZE];
	struct mdc_sb sb;
	uint64_t s, n;

	memset(&sb, 0, sizeof(sb));
	sb.bb_secs = 8;
	memset(log, 0xff, sizeof(log));
	CHECK(!mdc_badlog_entry(log, &sb, 0, &s, &n), "end");
	mdc_put64(log, (uint64_t)1000 << 10 | 8);
	mdc_put64(log + 8, (uint64_t)2000 << 10 | 0);
	CHECK(mdc_badlog_good(log, &sb, 990, 100) == 10, "before");
	CHECK(mdc_badlog_good(log, &sb, 1007, 1) == 0, "last");
	CHECK(mdc_badlog_good(log, &sb, 1008, 2000) == 2000, "after");
	sb.bb_shift = 63;
	CHECK(mdc_badlog_entry(log, &sb, 0, &s, &n) && n == 0, "shift");
	mdc_put64(log, (uint64_t)1 << 10 | 1023);
	CHECK(mdc_badlog_entry(log, &sb, 0, &s, &n) &&
	    s == (uint64_t)1 << 63 && n == UINT64_MAX - s, "shift");
	/* A full log has no terminator. */
	sb.bb_shift = 0;
	memset(log, 0, sizeof(log));
	CHECK(mdc_badlog_entry(log, &sb, 511, &s, &n) &&
	    !mdc_badlog_entry(log, &sb, 512, &s, &n), "full");
}

static void
bitmap(void)
{
	uint8_t bm[MDC_BMSBSIZE + 2];

	CHECK(mdc_bitmap_nbits(14336, 128) == 112, "bits");
	CHECK(mdc_bitmap_nbits(14337, 128) == 113, "bits");
	CHECK(mdc_bitmap_nbits(UINT64_MAX, 1) == UINT64_MAX, "bits");
	memset(bm, 0, sizeof(bm));
	bm[MDC_BMSBSIZE + 1] = 0x10;
	CHECK(mdc_bitmap_test(bm, sizeof(bm), 12) == 1 &&
	    mdc_bitmap_test(bm, sizeof(bm), 11) == 0, "bit 12");
	CHECK(mdc_bitmap_test(bm, sizeof(bm), 16) == 1, "not read");
}

/* 3.5: the same copy every time, and around bad blocks. */
static void
reading(struct t_kit *k)
{
	struct t_spec s;
	uint64_t sec, len;
	uint32_t i;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V12;
	s.level = 1;
	s.n = s.ndev = 2;
	s.devsize = 16384;
	s.data_offset = 2048;
	s.data_size = s.size = 14336;
	s.features = MDC_F_BADBLOCKS;
	s.resync = 0;
	t_build(k, &s);
	mdc_put64(k->badlog[0], (uint64_t)2148 << 10 | 8);
	CHECK(t_assemble(k) == MDC_OK && k->a.writev == MDC_E_BADBLOCKS,
	    "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_read_map(&k->a, 0, 1000, &i, &sec, &len) == MDC_OK &&
	    i == 0 && sec == 2048 && len == 100, "up to the bad ones");
	CHECK(mdc_read_map(&k->a, 100, 1000, &i, &sec, &len) == MDC_OK &&
	    i == 1 && len == 1000, "from the other");
	CHECK(mdc_read_map(&k->a, 108, 1000, &i, &sec, &len) == MDC_OK &&
	    i == 0 && len == 1000, "behind them");
	mdc_put64(k->badlog[1], (uint64_t)2150 << 10 | 1);
	CHECK(mdc_read_map(&k->a, 102, 9, &i, &sec, &len) ==
	    MDC_E_UNREADABLE, "bad on both");
	k->m[0].badlog = NULL;
	CHECK(mdc_read_map(&k->a, 0, 1, &i, &sec, &len) == MDC_OK && i == 1,
	    "log not read");
	k->m[1].sb.flags = MDC_DF_WRITEMOSTLY;
	k->m[0].badlog = k->badlog[0];
	CHECK(mdc_read_map(&k->a, 0, 1, &i, &sec, &len) == MDC_OK && i == 0 &&
	    mdc_resync_source(&k->a) == 0, "write-mostly");

	/* The order of 6.4, not that of the roles: chunk 1 is on 2 and 0. */
	s.features = 0;
	s.level = 10;
	s.layout = 0x102;
	s.chunk = 8;
	s.n = s.ndev = 3;
	t_build(k, &s);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_read_map(&k->a, 0, 8, &i, &sec, &len) == MDC_OK && i == 0,
	    "chunk 0 from %" PRIu32, i);
	CHECK(mdc_read_map(&k->a, 8, 8, &i, &sec, &len) == MDC_OK && i == 2 &&
	    sec == 2048 && len == 8, "chunk 1 from %" PRIu32, i);
	k->m[2].state = MDC_M_FAILED;
	CHECK(mdc_read_map(&k->a, 8, 8, &i, &sec, &len) == MDC_OK && i == 0 &&
	    sec == 2056, "chunk 1 from %" PRIu32 " without 2", i);
}

/* 1.3: an odd table has a half word at its end. */
static void
oddtable(struct t_kit *k)
{
	struct t_spec s;
	uint32_t a;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V11;
	s.level = 1;
	s.n = s.ndev = 1;
	s.devsize = 16384;
	s.data_offset = 8;
	s.data_size = s.size = 16000;
	t_build(k, &s);
	mdc_put32(k->raw[0] + S1_MAXDEV, 127);
	t_fix(k->raw[0], MDC_V11);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	a = mdc_sb_checksum(k->raw[0], &k->m[0].sb);
	k->raw[0][S1_ROLES + 126 * 2]--;
	CHECK(mdc_sb_checksum(k->raw[0], &k->m[0].sb) == a - 1, "tail");
	k->raw[0][S1_ROLES + 127 * 2]--;
	CHECK(mdc_sb_checksum(k->raw[0], &k->m[0].sb) == a - 1, "beyond");
}

int
main(void)
{
	struct t_kit *k = t_alloc(1, sizeof(*k));
	struct mdc_role *roles = t_alloc(MDC_MAXDEV, sizeof(*roles));
	unsigned i, made = 0;

	positions();
	bigendian(k);
	examples();
	large(roles);
	badlog();
	bitmap();
	reading(k);
	oddtable(k);
	for (i = 0; i < 60000; i++)
		roundtrip(roles, &made);
	printf("t_unit: %u geometries\n", made);
	return t_result("t_unit");
}
