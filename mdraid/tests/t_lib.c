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

#include "t_lib.h"

unsigned t_checks, t_failures;

int
t_result(const char *name)
{

	printf("%s: %u checks, %u failures\n", name, t_checks, t_failures);
	return t_failures != 0;
}

void *
t_alloc(size_t n, size_t size)
{
	void *p = calloc(n, size);

	if (p == NULL) {
		perror("calloc");
		exit(2);
	}
	return p;
}

size_t
t_load(const char *path, uint8_t *buf, size_t size)
{
	FILE *fp = fopen(path, "rb");
	size_t n;

	if (fp == NULL)
		return 0;
	n = fread(buf, 1, size, fp);
	fclose(fp);
	return n;
}

/* The same numbers everywhere, so that a failure can be repeated. */
static uint64_t t_state = 88172645463325252U;
static const uint8_t *t_input;
static size_t t_left;

uint32_t
t_rand(void)
{

	if (t_left >= 2) {
		t_left -= 2;
		t_input += 2;
		return mdc_le16(t_input - 2);
	}
	t_state ^= t_state << 13;
	t_state ^= t_state >> 7;
	t_state ^= t_state << 17;
	return (uint32_t)(t_state >> 16 & UINT32_MAX);
}

/* Take the next numbers from here. */
void
t_feed(const uint8_t *p, size_t size)
{

	t_input = p;
	t_left = size;
}

void
t_seed(uint64_t seed)
{

	t_state = seed * 0x9e3779b97f4a7c15U + 88172645463325252U;
	if (t_state == 0)
		t_state = 1;
}

/* Cut a line of a table.  Returns the number of columns. */
unsigned
t_split(char *line, char **col, unsigned max)
{
	unsigned n = 0;
	char *p = line;

	line[strcspn(line, "\n")] = '\0';
	for (;;) {
		if (n < max)
			col[n++] = p;
		if ((p = strchr(p, '\t')) == NULL)
			return n;
		*p++ = '\0';
	}
}

/* Correct the checksum. */
void
t_fix(uint8_t *raw, enum mdc_version v)
{
	struct mdc_sb sb;

	memset(&sb, 0, sizeof(sb));
	sb.version = v;
	if (v == MDC_V090) {
		sb.order = mdc_le32(raw) == MDC_MAGIC ?
		    MDC_ORDER_LE : MDC_ORDER_BE;
		mdc_putword(raw, sb.order, S0_CHECKSUM,
		    mdc_sb_checksum(raw, &sb));
		return;
	}
	sb.maxdev = mdc_le32(raw + S1_MAXDEV);
	if (sb.maxdev <= MDC_MAXDEV)
		mdc_put32(raw + S1_CHECKSUM, mdc_sb_checksum(raw, &sb));
}

static void
build1(struct t_kit *k, const struct t_spec *s, uint32_t i)
{
	uint8_t *r = k->raw[i];
	uint64_t sec;
	uint32_t j;

	(void)mdc_sb_position(s->version, s->devsize, &sec);
	mdc_put32(r + S1_MAGIC, MDC_MAGIC);
	mdc_put32(r + S1_MAJOR, 1);
	mdc_put32(r + S1_FEATURES, s->features |
	    (s->bitmap ? MDC_F_BITMAP : 0));
	for (j = 0; j < 16; j++) {
		r[S1_UUID + j] = (uint8_t)(j * 17);
		r[S1_DEVUUID + j] = (uint8_t)(i + 1);
	}
	memcpy(r + S1_NAME, "none:t", 6);
	mdc_put64(r + S1_CTIME, 1800000000);
	mdc_put32(r + S1_LEVEL, (uint32_t)s->level);
	mdc_put32(r + S1_LAYOUT, s->layout);
	mdc_put64(r + S1_SIZE, s->size);
	mdc_put32(r + S1_CHUNK, s->chunk);
	mdc_put32(r + S1_NROLES, s->n);
	mdc_put32(r + S1_BITMAP, !s->bitmap ? 0 :
	    s->version == MDC_V10 ? (uint32_t)-16 : 8);
	mdc_put64(r + S1_DATAOFF, s->data_offset);
	mdc_put64(r + S1_DATASIZE, s->data_size);
	mdc_put64(r + S1_SUPEROFF, sec);
	mdc_put32(r + S1_NUMBER, i);
	mdc_put16(r + S1_BBSECS, 8);
	mdc_put32(r + S1_BBOFF, s->version == MDC_V10 ? (uint32_t)-8 : 16);
	mdc_put64(r + S1_UTIME, 1800000001);
	mdc_put64(r + S1_EVENTS, s->events);
	mdc_put64(r + S1_RESYNC, s->resync);
	mdc_put32(r + S1_MAXDEV, 128);
	if (s->level > 0)
		mdc_put32(r + S1_LBS, 512);
	for (j = 0; j < 128; j++)
		mdc_put16(r + S1_ROLES + j * 2, j < s->n ? j : 0xffff);
}

static void
build090(struct t_kit *k, const struct t_spec *s, uint32_t i)
{
	const unsigned o = MDC_ORDER_LE;
	uint8_t *r = k->raw[i];
	uint32_t j, d;

	mdc_putword(r, o, S0_MAGIC, MDC_MAGIC);
	mdc_putword(r, o, S0_MINOR, 90);
	for (j = 0; j < 4; j++)
		mdc_putword(r, o, j == 0 ? S0_UUID0 : S0_UUID1 - 1 + j,
		    mdc_le32((const uint8_t *)"\0\021\042\063\104\125\146\167"
		    "\210\231\252\273\314\335\356\377" + j * 4));
	mdc_putword(r, o, S0_CTIME, 1800000000);
	mdc_putword(r, o, S0_LEVEL, (uint32_t)s->level);
	mdc_putword(r, o, S0_SIZE, (uint32_t)(s->size / 2));
	mdc_putword(r, o, S0_NDISKS, s->ndev);
	mdc_putword(r, o, S0_NROLES, s->n);
	mdc_putword(r, o, S0_UTIME, 1800000001);
	mdc_putword(r, o, S0_STATE, (s->resync == MDC_INSYNC ? 1U : 0) |
	    (s->bitmap ? S0_ST_BITMAP : 0));
	mdc_putword(r, o, S0_ACTIVE, s->n);
	mdc_putword(r, o, S0_WORKING, s->ndev);
	mdc_putword(r, o, S0_SPARE, s->ndev - s->n);
	mdc_putword64(r, o, S0_EVENTS, s->events);
	if (s->resync != 0) {
		mdc_putword64(r, o, S0_CPEVENTS, s->events);
		mdc_putword(r, o, S0_RESYNC, (uint32_t)(s->resync &
		    UINT32_MAX));
	}
	mdc_putword(r, o, S0_LAYOUT, s->layout);
	mdc_putword(r, o, S0_CHUNK, s->chunk * MDC_SECTOR);
	for (j = 0; j < s->ndev; j++) {
		d = S0_DISKS + j * S0_DISKWORDS;
		mdc_putword(r, o, d + D0_NUMBER, j);
		mdc_putword(r, o, d + D0_MAJOR, 7);
		mdc_putword(r, o, d + D0_MINOR, j);
		mdc_putword(r, o, d + D0_ROLE, j);
		mdc_putword(r, o, d + D0_STATE, j < s->n ? 6 : 0);
	}
	memcpy(r + S0_THIS * 4, r + (S0_DISKS + i * S0_DISKWORDS) * 4,
	    S0_DISKWORDS * 4);
}

void
t_build(struct t_kit *k, const struct t_spec *s)
{
	uint8_t *b;
	uint32_t i, j;

	memset(k, 0, sizeof(*k));
	k->spec = *s;
	k->nm = s->ndev;
	for (i = 0; i < s->ndev; i++) {
		if (s->version == MDC_V090)
			build090(k, s, i);
		else
			build1(k, s, i);
		t_fix(k->raw[i], s->version);
		k->m[i].devsize = s->devsize;
		k->m[i].raw = k->raw[i];
		memset(k->badlog[i], 0xff, sizeof(k->badlog[i]));
		k->m[i].badlog = k->badlog[i];
		b = k->bitmap[i];
		mdc_put32(b, 0x6d746962);
		mdc_put32(b + 4, 4);
		for (j = 0; j < 16; j++)
			b[8 + j] = (uint8_t)(j * 17);
		mdc_put64(b + 24, s->events);
		mdc_put64(b + 32, s->events);
		mdc_put64(b + 40, s->size);
		mdc_put32(b + 52, 65536);
		mdc_put32(b + 56, 5);
		if (s->bitmap)
			k->m[i].bitmap = b;
	}
}

void
t_decode(struct t_kit *k)
{
	unsigned i;

	for (i = 0; i < k->nm; i++)
		k->m[i].why = mdc_sb_decode(k->m[i].raw, k->spec.version,
		    k->m[i].devsize, 512, MDC_ORDER_LE, &k->m[i].sb);
}

enum mdc_error
t_assemble(struct t_kit *k)
{

	t_decode(k);
	return mdc_assemble(&k->a, k->m, k->nm, k->roles, MDC_MAXDEV);
}
