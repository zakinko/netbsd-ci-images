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

/* Placement of data: the specification section 6. */

#include "mdcore_impl.h"

/* 6.1 */
static enum mdc_error
mdc_linear_init(struct mdc_geom *g)
{
	struct mdc_role *r;
	uint64_t start = 0;
	uint32_t i;

	for (i = 0; i < g->n; i++) {
		r = &g->roles[i];
		if (g->chunk != 0)
			r->size -= r->size % g->chunk;
		if (r->size == 0)
			return MDC_E_DATA;
		r->start = start;
		if (mdc_add(start, r->size, &start))
			return MDC_E_SIZE;
	}
	g->sectors = start;
	return MDC_OK;
}

/*
 * 6.2.  There are no more zones than members, so zone j is kept in entry j of
 * the role table.
 */
static enum mdc_error
mdc_raid0_init(struct mdc_geom *g, int recorded)
{
	struct mdc_role *z;
	uint64_t prev, next, s, sum = 0;
	uint32_t i, width;

	if (g->chunk == 0)
		return MDC_E_CHUNK;
	for (i = 0; i < g->n; i++) {
		s = g->roles[i].size;
		s -= s % g->chunk;
		if (s == 0)
			return MDC_E_DATA;
		g->roles[i].size = s;
		/* The size Linux reports, also for a chunk like 12 KiB. */
		s &= ~(uint64_t)(g->chunk - 1);
		if (mdc_add(sum, s, &sum) || sum > MDC_MAXSECTORS)
			return MDC_E_SIZE;
	}
	g->sectors = sum;

	/*
	 * Each contribution is less than a chunk above what was added for it,
	 * so counting them in chunks cannot wrap.
	 */
	for (prev = 0, sum = 0;; prev = next) {
		next = UINT64_MAX;
		width = 0;
		for (i = 0; i < g->n; i++) {
			s = g->roles[i].size / g->chunk;
			if (s <= prev)
				continue;
			width++;
			if (s < next)
				next = s;
		}
		if (width == 0)
			break;
		z = &g->roles[g->nzones++];
		z->zstart = sum;
		z->zrow = prev;
		z->zwidth = width;
		sum += (next - prev) * width;
	}
	g->chunks = sum;

	if (g->nzones > 1 && g->roles[1].zwidth > 1) {
		if (!recorded || (g->layout != 1 && g->layout != 2))
			return MDC_E_AMBIGUOUS;
	} else
		g->layout = 2;
	return MDC_OK;
}

/* First role and size of the set that role d is in, 6.4. */
static void
mdc_raid10_set(const struct mdc_geom *g, uint32_t d, uint32_t *a, uint32_t *z)
{
	uint32_t i = d / g->setwidth;

	if (i >= g->nsets)
		i = g->nsets - 1;
	*a = i * g->setwidth;
	*z = i == g->nsets - 1 ? g->n - *a : g->setwidth;
}

static void
mdc_raid10_copy(const struct mdc_geom *g, uint64_t k, uint32_t copy,
    uint32_t *role, uint64_t *row)
{
	uint32_t j = copy / g->near, a, z, d;
	uint64_t v = k * g->near + copy % g->near;

	d = (uint32_t)(v % g->n);
	*row = v / g->n;
	if (g->offset)
		*row = *row * g->far + j;
	else
		*row += j * g->farrows;
	mdc_raid10_set(g, d, &a, &z);
	*role = a + (d - a + j * g->near) % z;
}

/* 6.4 */
static enum mdc_error
mdc_raid10_init(struct mdc_geom *g, uint64_t size)
{
	uint32_t copies, c, i, k, role[MDC_MAXCOPIES];
	uint64_t x, row;

	g->near = g->layout & 0xff;
	g->far = g->layout >> 8 & 0xff;
	g->offset = g->far > 1 && (g->layout >> 16 & 1) != 0;
	if (g->layout >> 19 != 0 || g->near == 0 || g->far == 0)
		return MDC_E_LAYOUT;
	copies = g->near * g->far;
	if (copies < 2 || copies > g->n || copies > MDC_MAXCOPIES)
		return MDC_E_LAYOUT;
	if (!mdc_pow2(g->chunk) || g->chunk < 8)
		return MDC_E_CHUNK;

	switch (g->layout >> 17 & 3) {
	case 0:
		g->setwidth = g->n;
		break;
	case 1:
		/* Narrower sets put two copies on one member. */
		g->setwidth = g->n / g->far;
		if (g->setwidth < copies)
			return MDC_E_LAYOUT;
		break;
	case 2:
		g->setwidth = copies;
		break;
	default:
		return MDC_E_LAYOUT;
	}
	g->nsets = g->n / g->setwidth;

	/*
	 * Refused by 6.4: a near copy that wraps to role 0 would lie where an
	 * offset copy of another chunk is.
	 */
	if (g->offset && g->near > 1 && g->n % g->near != 0)
		return MDC_E_LAYOUT;

	/*
	 * R / f rows hold first copies.  T p f / n rounded up is that number
	 * times f, because T p falls short of it by less than p and p f <= n.
	 */
	g->farrows = size / g->chunk / g->far;
	g->rows = g->farrows * g->far;
	if (mdc_mul(g->farrows, g->n, &x))
		return MDC_E_SIZE;
	g->chunks = x / g->near;
	if (g->chunks == 0 || mdc_mul(g->chunks, g->chunk, &g->sectors))
		return MDC_E_SIZE;

	/* The roles repeat after n chunks; copies must be on n members. */
	for (k = 0; k < g->n; k++)
		for (c = 0; c < copies; c++) {
			mdc_raid10_copy(g, k, c, &role[c], &row);
			for (i = 0; i < c; i++)
				if (role[i] == role[c])
					return MDC_E_LAYOUT;
		}
	return MDC_OK;
}

/* 6.5 and 6.6 */
static enum mdc_error
mdc_parity_init(struct mdc_geom *g, uint64_t size)
{
	uint64_t x;

	switch (g->level) {
	case 4:
		g->layout = 5;		/* parity last; byte 76 is ignored */
		break;
	case 5:
		if (g->layout > 5)
			return MDC_E_LAYOUT;
		break;
	default:
		if (g->layout > 5 && !(g->layout >= 8 && g->layout <= 10) &&
		    !(g->layout >= 16 && g->layout <= 20))
			return MDC_E_LAYOUT;
		break;
	}
	if (!mdc_pow2(g->chunk) || g->chunk < 8)
		return MDC_E_CHUNK;
	g->ndata = g->n - (g->level == 6 ? 2 : 1);
	g->rows = size / g->chunk;
	if (g->rows == 0 || mdc_mul(g->rows, g->ndata, &g->chunks) ||
	    mdc_mul(g->chunks, g->chunk, &x))
		return MDC_E_SIZE;
	g->sectors = x;
	return MDC_OK;
}

/*
 * Prepare the mapping.  size is the used size of a member; linear and RAID0
 * take roles[].size instead.  recorded says that layout can be trusted for
 * RAID0.  roles has n entries and is needed for linear and RAID0 only.
 */
enum mdc_error
mdc_geom_init(struct mdc_geom *g, int32_t level, uint32_t layout,
    uint32_t chunk, uint32_t n, uint64_t size, int recorded,
    struct mdc_role *roles)
{
	enum mdc_error error;
	uint32_t min;

	memset(g, 0, sizeof(*g));
	g->level = level;
	g->layout = layout;
	g->chunk = chunk;
	g->n = n;
	g->roles = roles;

	/* 7.1 items 3 and 5. */
	switch (level) {
	case -1:
	case 0:
	case 1:
		min = 1;
		break;
	case 4:
	case 5:
	case 10:
		min = 2;
		break;
	case 6:
		min = 4;
		break;
	default:
		return MDC_E_LEVEL;
	}
	if (n < min || n > MDC_MAXDEV)
		return MDC_E_NROLES;
	if (level > 0 && (size == 0 || size > MDC_MAXSECTORS))
		return MDC_E_SIZE;

	switch (level) {
	case -1:
		error = mdc_linear_init(g);
		break;
	case 0:
		error = mdc_raid0_init(g, recorded);
		break;
	case 1:
		if (layout != 0)
			return MDC_E_LAYOUT;
		g->sectors = size;
		error = MDC_OK;
		break;
	case 10:
		error = mdc_raid10_init(g, size);
		break;
	default:
		error = mdc_parity_init(g, size);
		break;
	}
	if (error == MDC_OK &&
	    (g->sectors == 0 || g->sectors > MDC_MAXSECTORS))
		error = MDC_E_SIZE;
	return error;
}

/* On how many roles is each sector? */
uint32_t
mdc_ncopies(const struct mdc_geom *g)
{

	switch (g->level) {
	case 1:
		return g->n;
	case 10:
		return g->near * g->far;
	default:
		return 1;
	}
}

/* The roles of P and Q in a row; for RAID4 and RAID5 *q is n. */
void
mdc_parity(const struct mdc_geom *g, uint64_t row, uint32_t *p, uint32_t *q)
{
	uint32_t n = g->n, m;

	*q = n;
	if (g->level == 6 && g->layout >= 16) {
		*q = n - 1;
		n--;
	}
	m = (uint32_t)(row % n);

	if (g->level != 6 || g->layout >= 16) {
		switch (g->layout & 15) {
		case 0:
		case 2:
			*p = n - 1 - m;
			break;
		case 1:
		case 3:
			*p = m;
			break;
		case 4:
			*p = 0;
			break;
		default:
			*p = n - 1;
			break;
		}
		return;
	}

	switch (g->layout) {
	case 0:
	case 2:
		*p = n - 1 - m;
		break;
	case 1:
	case 3:
	case 8:
		*p = m;
		break;
	case 4:
		*p = 0;
		break;
	case 5:
		*p = n - 2;
		break;
	case 9:
		*p = n - 1 - (m + 1) % n;
		break;
	default:
		*p = n - 1 - m;
		*q = (*p + n - 1) % n;
		return;
	}
	*q = (*p + 1) % n;
}

/*
 * The data chunks of a row either fill the free roles from 0 upwards, or
 * start behind the parity and wrap around.  first is the role where the
 * latter begin, over the number of roles they rotate in.
 */
static int
mdc_rotating(const struct mdc_geom *g, uint32_t p, uint32_t q,
    uint32_t *first, uint32_t *over)
{

	*over = g->n;
	if (g->level == 6 && g->layout >= 16) {
		*over = g->n - 1;
		*first = (p + 1) % *over;
		return g->layout == 18 || g->layout == 19;
	}
	if (g->level == 6 && g->layout != 10)
		*first = (q + 1) % g->n;
	else
		*first = (p + 1) % g->n;
	return g->layout == 2 || g->layout == 3 || g->layout == 10;
}

static uint32_t
mdc_data_role(const struct mdc_geom *g, uint64_t row, uint32_t i)
{
	uint32_t p, q, first, over, t;

	mdc_parity(g, row, &p, &q);
	if (mdc_rotating(g, p, q, &first, &over))
		return (first + i) % over;
	if (p > q) {
		t = p;
		p = q;
		q = t;
	}
	if (i >= p)
		i++;
	if (i >= q)
		i++;
	return i;
}

/* The inverse, for a role that holds data. */
static uint32_t
mdc_data_index(const struct mdc_geom *g, uint32_t p, uint32_t q, uint32_t role)
{
	uint32_t first, over;

	if (mdc_rotating(g, p, q, &first, &over))
		return (role + over - first) % over;
	return role - (role > p) - (role > q);
}

/* 6.6: the power of 2 by which the data of a role enters Q. */
uint32_t
mdc_qexp(const struct mdc_geom *g, uint64_t row, uint32_t role)
{
	uint32_t p, q, first, e, pp;

	if (g->layout >= 8 && g->layout <= 10)
		return role;
	mdc_parity(g, row, &p, &q);
	first = (q + 1) % g->n;
	e = (role + g->n - first) % g->n;
	pp = (p + g->n - first) % g->n;
	return e > pp ? e - 1 : e;
}

static const struct mdc_role *
mdc_zone(const struct mdc_geom *g, uint64_t k)
{
	uint32_t lo = 0, hi = g->nzones, mid;

	while (hi - lo > 1) {
		mid = lo + (hi - lo) / 2;
		if (g->roles[mid].zstart <= k)
			lo = mid;
		else
			hi = mid;
	}
	return &g->roles[lo];
}

static void
mdc_raid0_map(const struct mdc_geom *g, uint64_t k, uint32_t *role,
    uint64_t *row)
{
	const struct mdc_role *z = mdc_zone(g, k);
	uint32_t i, r;

	*row = z->zrow + (k - z->zstart) / z->zwidth;
	i = (uint32_t)((g->layout == 1 ? k : k - z->zstart) % z->zwidth);
	for (r = 0; r < g->n - 1; r++)
		if (g->roles[r].size / g->chunk > z->zrow && i-- == 0)
			break;
	*role = r;
}

static void
mdc_linear_map(const struct mdc_geom *g, uint64_t sector, uint32_t *role)
{
	uint32_t lo = 0, hi = g->n, mid;

	while (hi - lo > 1) {
		mid = lo + (hi - lo) / 2;
		if (g->roles[mid].start <= sector)
			lo = mid;
		else
			hi = mid;
	}
	*role = lo;
}

/*
 * Where is this sector of the array?  copy counts from 0 to mdc_ncopies() - 1.
 * *secp is a member data sector, to which the member's data_offset has to be
 * added.  *lenp, if not NULL, gets the number of sectors that are contiguous
 * from there on.
 */
enum mdc_error
mdc_map(const struct mdc_geom *g, uint64_t sector, uint32_t copy,
    uint32_t *role, uint64_t *secp, uint64_t *lenp)
{
	uint64_t k, row, len;
	uint32_t o;

	if (sector >= g->sectors || copy >= mdc_ncopies(g))
		return MDC_E_RANGE;

	if (g->level == 1) {
		*role = copy;
		*secp = sector;
		len = g->sectors - sector;
	} else if (g->level == -1) {
		mdc_linear_map(g, sector, role);
		*secp = sector - g->roles[*role].start;
		len = g->roles[*role].size - *secp;
	} else {
		k = sector / g->chunk;
		o = (uint32_t)(sector % g->chunk);
		if (g->level == 0)
			mdc_raid0_map(g, k, role, &row);
		else if (g->level == 10)
			mdc_raid10_copy(g, k, copy, role, &row);
		else {
			row = k / g->ndata;
			*role = mdc_data_role(g, row,
			    (uint32_t)(k % g->ndata));
		}
		*secp = row * g->chunk + o;
		len = g->chunk - o;
		if (len > g->sectors - sector)
			len = g->sectors - sector;
	}
	if (lenp != NULL)
		*lenp = len;
	return MDC_OK;
}

static int
mdc_raid0_unmap(const struct mdc_geom *g, uint32_t role, uint64_t row,
    uint64_t *k)
{
	const struct mdc_role *z;
	uint32_t j, r, i, w;

	if (row >= g->roles[role].size / g->chunk)
		return 0;
	for (j = g->nzones - 1; g->roles[j].zrow > row; j--)
		continue;
	z = &g->roles[j];
	for (i = 0, r = 0; r < role; r++)
		if (g->roles[r].size / g->chunk > z->zrow)
			i++;
	w = z->zwidth;
	if (g->layout == 1)
		i = (uint32_t)((i + w - z->zstart % w) % w);
	*k = z->zstart + (row - z->zrow) * w + i;
	return 1;
}

static int
mdc_raid10_unmap(const struct mdc_geom *g, uint32_t role, uint64_t row,
    uint64_t *k, uint32_t *copy)
{
	uint32_t j, a, z, d;
	uint64_t v;

	if (row >= g->rows)
		return 0;
	if (g->offset) {
		j = (uint32_t)(row % g->far);
		row /= g->far;
	} else {
		j = (uint32_t)(row / g->farrows);
		row %= g->farrows;
	}
	mdc_raid10_set(g, role, &a, &z);
	d = a + (role - a + z - j * g->near % z) % z;
	v = row * g->n + d;
	*k = v / g->near;
	*copy = j * g->near + (uint32_t)(v % g->near);
	return *k < g->chunks;
}

/* What does this member data sector of a role hold? */
enum mdc_error
mdc_unmap(const struct mdc_geom *g, uint32_t role, uint64_t sector,
    struct mdc_unmapped *u)
{
	uint64_t k = 0, row, a;
	uint32_t p, q;

	memset(u, 0, sizeof(*u));
	if (role >= g->n || sector > MDC_MAXSECTORS)
		return MDC_E_RANGE;

	switch (g->level) {
	case -1:
		if (sector >= g->roles[role].size)
			return MDC_OK;
		u->kind = MDC_DATA;
		u->sector = g->roles[role].start + sector;
		return MDC_OK;
	case 1:
		if (sector >= g->sectors)
			return MDC_OK;
		u->kind = MDC_DATA;
		u->sector = sector;
		u->copy = role;
		return MDC_OK;
	default:
		break;
	}

	row = sector / g->chunk;
	if (g->level == 0) {
		if (!mdc_raid0_unmap(g, role, row, &k))
			return MDC_OK;
	} else if (g->level == 10) {
		if (!mdc_raid10_unmap(g, role, row, &k, &u->copy))
			return MDC_OK;
	} else {
		if (row >= g->rows)
			return MDC_OK;
		u->row = row;
		mdc_parity(g, row, &p, &q);
		if (role == p || role == q) {
			u->kind = role == p ? MDC_PARITY_P : MDC_PARITY_Q;
			return MDC_OK;
		}
		k = row * g->ndata + mdc_data_index(g, p, q, role);
	}
	/* A RAID0 with an odd chunk ends before its last chunks do. */
	a = k * g->chunk + sector % g->chunk;
	if (a >= g->sectors)
		return MDC_OK;
	u->kind = MDC_DATA;
	u->sector = a;
	return MDC_OK;
}
