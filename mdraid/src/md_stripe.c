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
 * Rows of RAID4, RAID5 and RAID6 with members missing: the specification 6.5, 6.6.
 */

#include "mdcore_impl.h"

/*
 * The stretch of a row that has this sector of the array in it.  *role holds
 * the data, *msec is its member data sector, the same on all roles, and *lenp
 * says how far it goes within the chunk, at most len.
 */
enum mdc_error
mdc_row_map(const struct mdc_array *a, uint64_t sector, uint64_t len,
    uint32_t *role, uint64_t *row, uint64_t *msec, uint64_t *lenp)
{
	enum mdc_error e;
	uint64_t n;

	if (a->readv != MDC_OK)
		return a->readv;
	if (a->geom.level < 4 || a->geom.level > 6)
		return MDC_E_LEVEL;
	if ((e = mdc_map(&a->geom, sector, 0, role, msec, &n)) != MDC_OK)
		return e;
	*row = *msec / a->geom.chunk;
	*lenp = n < len ? n : len;
	return MDC_OK;
}

/*
 * Where a role has its share of such a stretch, counted from the start of the
 * device.  MDC_E_UNREADABLE if it has no member in sync, or not all of the
 * stretch is good.
 */
enum mdc_error
mdc_role_map(const struct mdc_array *a, uint32_t role, uint64_t msec,
    uint64_t len, uint32_t *member, uint64_t *secp)
{
	const struct mdc_member *m;
	uint32_t i;

	if (a->readv != MDC_OK)
		return a->readv;
	if (role >= a->geom.n || msec >= a->size || len > a->size - msec)
		return MDC_E_RANGE;
	i = a->roles[role].member;
	if (i == MDC_NOMEMBER || a->members[i].state != MDC_M_ACTIVE)
		return MDC_E_UNREADABLE;
	m = &a->members[i];
	*member = i;
	*secp = m->sb.data_offset + msec;
	if ((m->sb.features & MDC_F_BADBLOCKS) && (m->badlog == NULL ||
	    mdc_badlog_good(m->badlog, &m->sb, *secp, len) != len))
		return MDC_E_UNREADABLE;
	return MDC_OK;
}

/* 6.6: bytes are polynomials modulo x^8 + x^4 + x^3 + x^2 + 1. */
static uint8_t
mdc_gfmul(uint8_t x, uint8_t y)
{
	unsigned r = 0, a = x, b;

	for (b = y; b != 0; b >>= 1) {
		if (b & 1)
			r ^= a;
		a = a << 1 ^ (a & 0x80 ? 0x11dU : 0);
	}
	return (uint8_t)r;
}

/* 2^e; the powers repeat after 255. */
static uint8_t
mdc_gfpow2(uint32_t e)
{
	uint8_t r = 1;

	for (e %= 255; e > 0; e--)
		r = mdc_gfmul(r, 2);
	return r;
}

/* 1 / x, which is x^254, for x other than 0. */
static uint8_t
mdc_gfinv(uint8_t x)
{
	uint8_t r = 1;
	unsigned i;

	for (i = 0; i < 254; i++)
		r = mdc_gfmul(r, x);
	return r;
}

/* Multiplication by c is linear, so it can be done by halves of a byte. */
static void
mdc_gftable(uint8_t *lo, uint8_t *hi, uint8_t c)
{
	unsigned j;

	for (j = 0; j < 16; j++) {
		lo[j] = mdc_gfmul(c, (uint8_t)j);
		hi[j] = mdc_gfmul(c, (uint8_t)(j << 4));
	}
}

static void
mdc_gfscale(uint8_t *d, uint8_t c, size_t len)
{
	uint8_t lo[16], hi[16];
	size_t i;

	mdc_gftable(lo, hi, c);
	for (i = 0; i < len; i++)
		d[i] = lo[d[i] & 15] ^ hi[d[i] >> 4];
}

/* d += c * s */
static void
mdc_gfaddmul(uint8_t *d, const uint8_t *s, uint8_t c, size_t len)
{
	uint8_t lo[16], hi[16];
	size_t i;

	mdc_gftable(lo, hi, c);
	for (i = 0; i < len; i++)
		d[i] ^= lo[s[i] & 15] ^ hi[s[i] >> 4];
}

/*
 * Work out what is missing in one stretch of a row.  buf has a pointer to len
 * bytes for each role; those with have[role] not zero have been read, the
 * others are filled in, parity included.
 */
enum mdc_error
mdc_rebuild(const struct mdc_geom *g, uint64_t row, uint8_t *const *buf,
    const uint8_t *have, size_t len)
{
	uint32_t p, q, r, nmiss = 0, x = MDC_NOMEMBER, y = MDC_NOMEMBER;
	uint8_t cx, cy;

	if (g->level < 4 || g->level > 6 || row >= g->rows)
		return MDC_E_RANGE;
	mdc_parity(g, row, &p, &q);
	for (r = 0; r < g->n; r++) {
		if (have[r])
			continue;
		nmiss++;
		if (r == p || r == q)
			continue;
		if (x == MDC_NOMEMBER)
			x = r;
		else
			y = r;
	}
	if (nmiss > (g->level == 6 ? 2U : 1U))
		return MDC_E_UNREADABLE;

	if (y != MDC_NOMEMBER) {
		/* Two data chunks: collect P + P' in x and Q + Q' in y. */
		memcpy(buf[x], buf[p], len);
		memcpy(buf[y], buf[q], len);
		for (r = 0; r < g->n; r++) {
			if (r == p || r == q || r == x || r == y)
				continue;
			mdc_xor(buf[x], buf[r], len);
			mdc_gfaddmul(buf[y], buf[r],
			    mdc_gfpow2(mdc_qexp(g, row, r)), len);
		}
		cx = mdc_gfpow2(mdc_qexp(g, row, x));
		cy = mdc_gfpow2(mdc_qexp(g, row, y));
		/* D_y = (2^e(x) (P + P') + (Q + Q')) / (2^e(x) + 2^e(y)) */
		mdc_gfaddmul(buf[y], buf[x], cx, len);
		mdc_gfscale(buf[y], mdc_gfinv(cx ^ cy), len);
		mdc_xor(buf[x], buf[y], len);
		return MDC_OK;
	}
	if (x != MDC_NOMEMBER && have[p]) {
		memcpy(buf[x], buf[p], len);
		for (r = 0; r < g->n; r++)
			if (r != p && r != q && r != x)
				mdc_xor(buf[x], buf[r], len);
	} else if (x != MDC_NOMEMBER) {
		memcpy(buf[x], buf[q], len);
		for (r = 0; r < g->n; r++)
			if (r != p && r != q && r != x)
				mdc_gfaddmul(buf[x], buf[r],
				    mdc_gfpow2(mdc_qexp(g, row, r)), len);
		mdc_gfscale(buf[x],
		    mdc_gfinv(mdc_gfpow2(mdc_qexp(g, row, x))), len);
	}
	if (!have[p]) {
		memset(buf[p], 0, len);
		for (r = 0; r < g->n; r++)
			if (r != p && r != q)
				mdc_xor(buf[p], buf[r], len);
	}
	if (q < g->n && !have[q]) {
		memset(buf[q], 0, len);
		for (r = 0; r < g->n; r++)
			if (r != p && r != q)
				mdc_gfaddmul(buf[q], buf[r],
				    mdc_gfpow2(mdc_qexp(g, row, r)), len);
	}
	return MDC_OK;
}
