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
 * tests/vectors: every line of superblocks.tsv, every line of maps/, and
 * every sector of images/ including P and Q.
 *
 * usage: t_vectors vector-directory image-directory
 */

#include "t_lib.h"

#include <dirent.h>

#define	NCOL	22
#define	MAXIMG	(24 * 1024 * 1024)

static const char *vdir, *idir;
static uint8_t *img[T_MAXDEV];
static size_t imgsize[T_MAXDEV];

static uint64_t
num(const char *s)
{

	return strcmp(s, "-") == 0 ? 0 : strtoull(s, NULL, 0);
}

static void
loadimage(const char *name, unsigned i)
{
	char path[1024];

	snprintf(path, sizeof(path), "%s/%s.m%u", idir, name, i);
	imgsize[i] = t_load(path, img[i], MAXIMG);
}

static enum mdc_version
version(const char *s)
{
	int v;

	for (v = 0; v < MDC_NVERSIONS; v++)
		if (strcmp(s, mdc_strversion((enum mdc_version)v)) == 0)
			return (enum mdc_version)v;
	abort();
}

static void
superblock(char **c)
{
	uint8_t raw[MDC_SBSIZE];
	struct mdc_sb sb;
	char path[1024];
	const char *id = c[1];
	enum mdc_version v = version(c[3]);
	enum mdc_error e;
	uint64_t sec = num(c[4]), devsize, pos, resync;
	uint32_t role;
	int old = v == MDC_V090;

	if (strcmp(c[0], "images") == 0) {
		loadimage(c[1], 0);
		snprintf(path, sizeof(path), "%s/%s.m%s", idir, c[1], c[2]);
		devsize = t_load(path, img[0], MAXIMG) / 512;
		CHECK(devsize >= sec + 8, "%s: short image", path);
		if (devsize < sec + 8)
			return;
		memcpy(raw, img[0] + sec * 512, sizeof(raw));
	} else {
		snprintf(path, sizeof(path), "%s/superblocks/%s/m%s.sb.bin",
		    vdir, c[1], c[2]);
		CHECK(t_load(path, raw, sizeof(raw)) == sizeof(raw), "%s",
		    path);
		devsize = old ? sec + 128 : v == MDC_V10 ? sec + 16 :
		    num(c[10]) + num(c[11]);
	}
	CHECK(mdc_sb_position(v, devsize, &pos) == MDC_OK && pos == sec,
	    "%s: position %" PRIu64, id, pos);
	e = mdc_sb_decode(raw, v, devsize, 512, MDC_ORDER_LE, &sb);
	CHECK(e == MDC_OK, "%s m%s: %s", id, c[2], mdc_strerror(e));
	if (e != MDC_OK)
		return;
	CHECK(sb.level == strtol(c[5], NULL, 10), "%s", id);
	CHECK(sb.layout == num(c[6]), "%s", id);
	CHECK(sb.nroles == num(c[7]), "%s", id);
	CHECK(sb.chunk == num(c[8]) / (old ? 512 : 1), "%s", id);
	CHECK(sb.size == num(c[9]) * (old ? 2 : 1), "%s", id);
	CHECK(sb.data_offset == num(c[10]), "%s", id);
	if (!old)
		CHECK(sb.data_size == num(c[11]), "%s", id);
	CHECK(sb.events == num(c[12]), "%s", id);
	resync = strcmp(c[13], "none") == 0 || strcmp(c[13], "clean") == 0 ?
	    MDC_INSYNC : num(c[13]);
	CHECK(sb.resync == resync, "%s: %" PRIu64, id, sb.resync);
	if (!old)
		CHECK(sb.features == num(c[14]), "%s", id);
	role = strcmp(c[15], "spare") == 0 ? MDC_ROLE_SPARE :
	    strcmp(c[15], "journal") == 0 ? MDC_ROLE_JOURNAL :
	    (uint32_t)num(c[15]);
	CHECK(sb.role == role, "%s: role %" PRIu32, id, sb.role);
	CHECK(sb.number == num(c[16]), "%s", id);
	if (strcmp(c[17], "-") != 0)
		CHECK(sb.recovery == num(c[17]), "%s", id);
	CHECK(sb.bitmap_off == strtol(strcmp(c[18], "-") == 0 ? "0" : c[18],
	    NULL, 10) || !(sb.features & MDC_F_BITMAP), "%s", id);
	if (strcmp(c[19], "-") != 0)
		CHECK(sb.bb_off == strtol(c[19], NULL, 10), "%s", id);
	CHECK(sb.lbs == num(c[20]), "%s", id);
	CHECK(sb.checksum == strtoull(c[21], NULL, 16), "%s", id);
	CHECK(mdc_sb_checksum(raw, &sb) == sb.checksum, "%s", id);
}

static unsigned
superblocks(void)
{
	char path[1024], line[1024], *c[NCOL];
	FILE *fp;
	unsigned n = 0;

	snprintf(path, sizeof(path), "%s/superblocks.tsv", vdir);
	if ((fp = fopen(path, "r")) == NULL) {
		perror(path);
		exit(2);
	}
	while (fgets(line, sizeof(line), fp) != NULL)
		if (t_split(line, c, NCOL) == NCOL && strcmp(c[0], "set") != 0) {
			superblock(c);
			n++;
		}
	fclose(fp);
	return n;
}

/* large/large.tsv: arrays of terabytes, and of many members. */
static unsigned
large(void)
{
	static uint8_t raw[MDC_SBSIZE];
	char path[1024], line[1024], *c[10];
	enum mdc_version v;
	enum mdc_error e;
	struct mdc_sb sb;
	uint64_t pos;
	unsigned n = 0;
	FILE *fp;

	snprintf(path, sizeof(path), "%s/large/large.tsv", vdir);
	if ((fp = fopen(path, "r")) == NULL) {
		perror(path);
		exit(2);
	}
	while (fgets(line, sizeof(line), fp) != NULL) {
		if (t_split(line, c, 10) != 10 || strcmp(c[0], "array") == 0)
			continue;
		n++;
		snprintf(path, sizeof(path), "%s/large/%s.m0.sb.bin", vdir,
		    c[0]);
		CHECK(t_load(path, raw, sizeof(raw)) == sizeof(raw), "%s",
		    path);
		v = version(c[1]);
		CHECK(mdc_sb_position(v, num(c[2]), &pos) == MDC_OK &&
		    pos == num(c[3]), "%s: position %" PRIu64, c[0], pos);
		e = mdc_sb_decode(raw, v, num(c[2]), 512, MDC_ORDER_LE, &sb);
		CHECK(e == MDC_OK, "%s: %s", c[0], mdc_strerror(e));
		if (e != MDC_OK)
			continue;
		CHECK(sb.level == strtol(c[4], NULL, 10) &&
		    sb.nroles == num(c[5]) && sb.data_offset == num(c[7]) &&
		    sb.data_size == num(c[8]) && sb.size == num(c[9]) &&
		    (v == MDC_V090 || sb.maxdev == num(c[6])), "%s: %" PRIu64
		    " of %" PRIu64, c[0], sb.size, sb.data_size);
	}
	fclose(fp);
	return n;
}

/* An implementation of the field of 6.6 that is as plain as can be. */
static uint8_t
gfmul(uint8_t x, uint32_t e)
{

	while (e-- > 0)
		x = (uint8_t)((x << 1 & 0xff) ^ (x & 0x80 ? 0x1d : 0));
	return x;
}

static void
pattern(uint8_t *buf, uint64_t sector)
{
	char s[24];
	unsigned i;

	snprintf(s, sizeof(s), "%015" PRIu64 "\n", sector);
	for (i = 0; i < 32; i++)
		memcpy(buf + i * 16, s, 16);
}

/* P and Q of every row, from the data where the core says it is. */
static void
parity(const char *name, const struct mdc_array *a)
{
	const struct mdc_geom *g = &a->geom;
	const struct mdc_member *m;
	struct mdc_unmapped u;
	uint8_t p[512], q[512], *d;
	uint64_t s, row;
	uint32_t r, i, e, pr, qr;
	size_t off;

	for (s = 0; s < g->rows * g->chunk; s++) {
		row = s / g->chunk;
		memset(p, 0, sizeof(p));
		memset(q, 0, sizeof(q));
		mdc_parity(g, row, &pr, &qr);
		for (r = 0; r < g->n; r++) {
			if (mdc_unmap(g, r, s, &u) != MDC_OK)
				abort();
			if (u.kind != MDC_DATA) {
				if (r != pr && r != qr)
					abort();
				continue;
			}
			m = &a->members[a->roles[r].member];
			off = (size_t)(m->sb.data_offset + s) * 512;
			d = img[a->roles[r].member] + off;
			e = g->level == 6 ? mdc_qexp(g, row, r) : 0;
			for (i = 0; i < 512; i++) {
				p[i] = (uint8_t)(p[i] ^ d[i]);
				if (g->level == 6)
					q[i] = (uint8_t)(q[i] ^
					    gfmul(d[i], e));
			}
		}
		m = &a->members[a->roles[pr].member];
		off = (size_t)(m->sb.data_offset + s) * 512;
		CHECK(memcmp(img[a->roles[pr].member] + off, p, 512) == 0,
		    "%s: P at %" PRIu64, name, s);
		if (qr < g->n)
			CHECK(memcmp(img[a->roles[qr].member] + off, q,
			    512) == 0, "%s: Q at %" PRIu64, name, s);
	}
}

/* All sectors of the array, and all of the members back to the array. */
static void
contents(const char *name, const struct mdc_array *a)
{
	const struct mdc_geom *g = &a->geom;
	struct mdc_unmapped u;
	uint8_t want[512];
	uint64_t s, sec, len, seen = 0;
	uint32_t c, r, i;
	size_t off;

	for (s = 0; s < g->sectors; s++) {
		pattern(want, s);
		CHECK(mdc_read_map(a, s, 1, &i, &sec, &len) == MDC_OK &&
		    len == 1 && memcmp(img[i] + sec * 512, want, 512) == 0,
		    "%s: sector %" PRIu64, name, s);
		for (c = 0; c < mdc_ncopies(g); c++) {
			CHECK(mdc_map(g, s, c, &r, &sec, &len) == MDC_OK &&
			    r < g->n && len >= 1, "%s", name);
			i = a->roles[r].member;
			off = (size_t)(sec + a->members[i].sb.data_offset) *
			    512;
			CHECK(off + 512 <= imgsize[i] &&
			    memcmp(img[i] + off, want, 512) == 0,
			    "%s: sector %" PRIu64 " copy %" PRIu32, name, s,
			    c);
			CHECK(mdc_unmap(g, r, sec, &u) == MDC_OK &&
			    u.kind == MDC_DATA && u.sector == s &&
			    u.copy == c, "%s: back from %" PRIu32 ":%" PRIu64
			    " to %" PRIu64 " copy %" PRIu32, name, r, sec,
			    u.sector, u.copy);
		}
	}
	/* Nothing else may claim to be data. */
	for (r = 0; r < g->n; r++)
		for (s = 0; s < a->members[a->roles[r].member].sb.data_size;
		    s++)
			if (mdc_unmap(g, r, s, &u) == MDC_OK &&
			    u.kind == MDC_DATA)
				seen++;
	CHECK(seen == g->sectors * mdc_ncopies(g), "%s: %" PRIu64
	    " sectors of data", name, seen);
}

/* A file of maps/, if there is one. */
static unsigned
map(const char *name, const struct mdc_geom *g)
{
	char path[1024], line[1024], want[256], got[256], *col[4];
	uint64_t k, sec, row;
	uint32_t c, r, p, q;
	unsigned n = 0, nc;
	size_t l;
	FILE *fp;

	snprintf(path, sizeof(path), "%s/maps/%s.tsv", vdir, name);
	if ((fp = fopen(path, "r")) == NULL)
		return 0;
	while (fgets(line, sizeof(line), fp) != NULL) {
		if (line[0] < '0' || line[0] > '9')
			continue;
		nc = t_split(line, col, 4);
		k = num(col[0]);
		snprintf(want, sizeof(want), "%s", col[1]);
		for (l = 0, c = 0; c < mdc_ncopies(g); c++) {
			if (mdc_map(g, k * g->chunk, c, &r, &sec, NULL) !=
			    MDC_OK) {
				CHECK(0, "%s: chunk %" PRIu64, name, k);
				break;
			}
			l += (size_t)snprintf(got + l, sizeof(got) - l,
			    "%s%" PRIu32 ":%" PRIu64, c ? " " : "", r,
			    sec / g->chunk);
		}
		CHECK(strcmp(want, got) == 0, "%s: chunk %" PRIu64
		    ": %s, not %s", name, k, got, want);
		if (g->ndata != 0) {
			row = k / g->ndata;
			mdc_parity(g, row, &p, &q);
			CHECK(nc >= 3 && p == num(col[2]), "%s: P", name);
			if (g->level == 6)
				CHECK(nc >= 4 && q == num(col[3]), "%s: Q",
				    name);
		}
		n++;
	}
	CHECK(n == (g->sectors + g->chunk - 1) / g->chunk ||
	    g->level == 0, "%s: %u chunks", name, n);
	fclose(fp);
	return n;
}

/* The size the kernel reported. */
static uint64_t
reported(const char *name)
{
	uint8_t buf[2048];
	char path[1024], *p;
	size_t n;

	snprintf(path, sizeof(path), "%s/images/%s/array.json", vdir, name);
	n = t_load(path, buf, sizeof(buf) - 1);
	buf[n] = '\0';
	if ((p = strstr((char *)buf, "\"sectors\": \"")) == NULL)
		return 0;
	return strtoull(p + 12, NULL, 10);
}

static void
image(const char *name, struct t_kit *k, unsigned *nmap)
{
	enum mdc_error e;
	uint64_t sec;
	unsigned i, v;

	memset(k, 0, sizeof(*k));
	for (i = 0; i < T_MAXDEV; i++) {
		loadimage(name, i);
		if (imgsize[i] == 0)
			break;
		k->m[i].devsize = imgsize[i] / 512;
		k->m[i].why = MDC_E_MAGIC;
		for (v = 0; v < MDC_NVERSIONS &&
		    k->m[i].why != MDC_OK; v++) {
			if (mdc_sb_position((enum mdc_version)v,
			    k->m[i].devsize, &sec) != MDC_OK)
				continue;
			k->m[i].raw = img[i] + sec * 512;
			k->m[i].why = mdc_sb_decode(k->m[i].raw,
			    (enum mdc_version)v, k->m[i].devsize, 512,
			    MDC_ORDER_LE, &k->m[i].sb);
		}
		if (k->m[i].sb.features & MDC_F_BITMAP)
			k->m[i].bitmap = k->m[i].raw +
			    k->m[i].sb.bitmap_off * 512;
	}
	k->nm = i;
	e = mdc_assemble(&k->a, k->m, k->nm, k->roles, MDC_MAXDEV);
	if (strcmp(name, "r10-f3-7-set1") == 0) {
		/* 6.4: two copies on one member, to be refused. */
		CHECK(e == MDC_E_LAYOUT, "%s: %s", name, mdc_strerror(e));
		return;
	}
	CHECK(e == MDC_OK && k->a.missing == 0, "%s: %s", name,
	    mdc_strerror(e));
	if (e != MDC_OK)
		return;
	CHECK(k->a.writev == MDC_OK, "%s: %s", name,
	    mdc_strerror(k->a.writev));
	CHECK(k->a.geom.sectors == reported(name), "%s: %" PRIu64 " sectors",
	    name, k->a.geom.sectors);
	*nmap += map(name, &k->a.geom);
	contents(name, &k->a);
	if (k->a.geom.level >= 4 && k->a.geom.level <= 6)
		parity(name, &k->a);
}

int
main(int argc, char **argv)
{
	struct t_kit *k = t_alloc(1, sizeof(*k));
	struct dirent *d;
	char path[1024];
	unsigned i, nsb, nlarge, nimg = 0, nmap = 0;
	DIR *dir;

	if (argc != 3)
		return 2;
	vdir = argv[1];
	idir = argv[2];
	for (i = 0; i < T_MAXDEV; i++)
		img[i] = t_alloc(1, MAXIMG);
	nsb = superblocks();
	nlarge = large();

	snprintf(path, sizeof(path), "%s/images", vdir);
	if ((dir = opendir(path)) == NULL) {
		perror(path);
		return 2;
	}
	while ((d = readdir(dir)) != NULL)
		if (d->d_name[0] != '.') {
			image(d->d_name, k, &nmap);
			nimg++;
		}
	closedir(dir);
	printf("t_vectors: %u superblocks and %u of large arrays, %u images, "
	    "%u chunks of maps\n", nsb, nlarge, nimg, nmap);
	CHECK(nsb >= 305 && nlarge >= 16 && nimg >= 54, "vectors are missing");
	return t_result("t_vectors");
}
