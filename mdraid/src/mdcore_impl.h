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

#ifndef _MDCORE_IMPL_H_
#define	_MDCORE_IMPL_H_

#if defined(_KERNEL)
#include <sys/param.h>
#include <sys/systm.h>
#elif defined(_STANDALONE)
#include <lib/libsa/stand.h>	/* boot programs of NetBSD */
#else
#include <string.h>
#endif

#include "mdcore.h"

/*
 * Bytes are taken one at a time: the buffers need not be aligned and the
 * host may have either byte order.
 */
static inline uint32_t
mdc_le16(const uint8_t *p)
{

	return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static inline uint32_t
mdc_le32(const uint8_t *p)
{

	return mdc_le16(p) | mdc_le16(p + 2) << 16;
}

static inline uint64_t
mdc_le64(const uint8_t *p)
{

	return (uint64_t)mdc_le32(p) | (uint64_t)mdc_le32(p + 4) << 32;
}

static inline int32_t
mdc_s32(uint32_t v)
{

	if (v <= INT32_MAX)
		return (int32_t)v;
	return -(int32_t)(UINT32_MAX - v) - 1;
}

static inline void
mdc_put16(uint8_t *p, uint32_t v)
{

	p[0] = (uint8_t)(v & 0xff);
	p[1] = (uint8_t)(v >> 8 & 0xff);
}

static inline void
mdc_put32(uint8_t *p, uint32_t v)
{

	mdc_put16(p, v & 0xffff);
	mdc_put16(p + 2, v >> 16);
}

static inline void
mdc_put64(uint8_t *p, uint64_t v)
{

	mdc_put32(p, (uint32_t)(v & UINT32_MAX));
	mdc_put32(p + 4, (uint32_t)(v >> 32));
}

/* A 0.90 superblock is made of words in the order of its writer. */
static inline uint32_t
mdc_word(const uint8_t *raw, unsigned order, unsigned w)
{
	const uint8_t *p = raw + (size_t)w * 4;

	if (order != MDC_ORDER_BE)
		return mdc_le32(p);
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	    (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

static inline void
mdc_putword(uint8_t *raw, unsigned order, unsigned w, uint32_t v)
{
	uint8_t *p = raw + (size_t)w * 4;

	if (order != MDC_ORDER_BE) {
		mdc_put32(p, v);
		return;
	}
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16 & 0xff);
	p[2] = (uint8_t)(v >> 8 & 0xff);
	p[3] = (uint8_t)(v & 0xff);
}

/* These return nonzero on overflow. */
static inline int
mdc_mul(uint64_t a, uint64_t b, uint64_t *r)
{

	if (a != 0 && b > UINT64_MAX / a)
		return 1;
	*r = a * b;
	return 0;
}

static inline int
mdc_add(uint64_t a, uint64_t b, uint64_t *r)
{

	if (b > UINT64_MAX - a)
		return 1;
	*r = a + b;
	return 0;
}

/* A position relative to another; the offset may be negative. */
static inline int
mdc_rel(uint64_t a, int32_t off, uint64_t *r)
{
	uint64_t d;

	if (off >= 0)
		return mdc_add(a, (uint64_t)off, r);
	d = (uint64_t)-(int64_t)off;
	if (d > a)
		return 1;
	*r = a - d;
	return 0;
}

static inline int
mdc_pow2(uint32_t v)
{

	return v != 0 && (v & (v - 1)) == 0;
}

/* Do [a, a + alen) and [b, b + blen) meet?  The ends must not wrap. */
static inline int
mdc_overlap(uint64_t a, uint64_t alen, uint64_t b, uint64_t blen)
{

	return a < b + blen && b < a + alen;
}

/* d ^= s.  Whole words if possible; the buffers need not be aligned. */
static inline void
mdc_xor(uint8_t *d, const uint8_t *s, size_t len)
{
	uint64_t x, y;

	for (; len >= sizeof(x); len -= sizeof(x)) {
		memcpy(&x, d, sizeof(x));
		memcpy(&y, s, sizeof(y));
		x ^= y;
		memcpy(d, &x, sizeof(x));
		d += sizeof(x);
		s += sizeof(x);
	}
	for (; len > 0; len--)
		*d++ ^= *s++;
}

/* 5.5: without a position there is no bitmap, whatever the feature says. */
static inline int
mdc_hasbitmap(const struct mdc_sb *sb)
{

	return (sb->features & MDC_F_BITMAP) != 0 && sb->bitmap_off != 0;
}

/* 1.x byte offsets, 1.2. */
#define	S1_MAGIC	0
#define	S1_MAJOR	4
#define	S1_FEATURES	8
#define	S1_PAD0		12
#define	S1_UUID		16
#define	S1_NAME		32
#define	S1_CTIME	64
#define	S1_LEVEL	72
#define	S1_LAYOUT	76
#define	S1_SIZE		80
#define	S1_CHUNK	88
#define	S1_NROLES	92
#define	S1_BITMAP	96
#define	S1_NEWOFFSET	124
#define	S1_DATAOFF	128
#define	S1_DATASIZE	136
#define	S1_SUPEROFF	144
#define	S1_RECOVERY	152
#define	S1_NUMBER	160
#define	S1_DEVUUID	168
#define	S1_FLAGS	184
#define	S1_BBSHIFT	185
#define	S1_BBSECS	186
#define	S1_BBOFF	188
#define	S1_UTIME	192
#define	S1_EVENTS	200
#define	S1_RESYNC	208
#define	S1_CHECKSUM	216
#define	S1_MAXDEV	220
#define	S1_LBS		224
#define	S1_PAD1		228
#define	S1_ROLES	256

/* 0.90 word indices, 1.5. */
#define	S0_MAGIC	0
#define	S0_MAJOR	1
#define	S0_MINOR	2
#define	S0_UUID0	5
#define	S0_CTIME	6
#define	S0_LEVEL	7
#define	S0_SIZE		8
#define	S0_NDISKS	9
#define	S0_NROLES	10
#define	S0_UUID1	13
#define	S0_NCONST	32		/* words compared in 3.2 */
#define	S0_UTIME	32
#define	S0_STATE	33
#define	S0_ACTIVE	34
#define	S0_WORKING	35
#define	S0_FAILED	36
#define	S0_SPARE	37
#define	S0_CHECKSUM	38
#define	S0_EVENTS	39
#define	S0_CPEVENTS	41
#define	S0_RESYNC	43
#define	S0_LAYOUT	64
#define	S0_CHUNK	65
#define	S0_DISKS	128
#define	S0_DISKWORDS	32
#define	S0_THIS		992
#define	S0_WORDS	1024

/*
 * The highest position we write.  All ones means something else, 3.5, and it
 * stays a multiple of 8.
 */
#define	S0_MAXRESYNC	(UINT32_MAX - 7)

#define	S0_ST_CLEAN	0x001U
#define	S0_ST_CLUSTERED	0x020U
#define	S0_ST_BITMAP	0x100U

/* Words of a descriptor and its state bits. */
#define	D0_NUMBER	0
#define	D0_MAJOR	1
#define	D0_MINOR	2
#define	D0_ROLE		3
#define	D0_STATE	4
#define	D0_FAILED	0x00001U
#define	D0_ACTIVE	0x00002U
#define	D0_SYNC		0x00004U
#define	D0_REMOVED	0x00008U
#define	D0_WRITEMOSTLY	0x00200U
#define	D0_FAILFAST	0x00400U
#define	D0_JOURNAL	0x40000U

#define	MDC_MAGIC	0xa92b4efcU
#define	MDC_MINDATA	10		/* sectors, 1.4 item 7 */
#define	MDC_BM090_OFF	8		/* 5.1 */
#define	MDC_BM090_SECS	120U

/* An event count in 0.90, 1.5: low word first unless big-endian. */
static inline uint64_t
mdc_word64(const uint8_t *raw, unsigned order, unsigned w)
{
	uint64_t a = mdc_word(raw, order, w), b = mdc_word(raw, order, w + 1);

	return order == MDC_ORDER_BE ? a << 32 | b : b << 32 | a;
}

static inline void
mdc_putword64(uint8_t *raw, unsigned order, unsigned w, uint64_t v)
{
	uint32_t lo = (uint32_t)(v & UINT32_MAX), hi = (uint32_t)(v >> 32);

	mdc_putword(raw, order, w, order == MDC_ORDER_BE ? hi : lo);
	mdc_putword(raw, order, w + 1, order == MDC_ORDER_BE ? lo : hi);
}

/*
 * 4.2: each update adds one, and one event takes a few.  Stop long before the
 * count wraps.  This number is a choice, the format has none.
 */
#define	MDC_MAXEVENTS	(UINT64_MAX - 16)

/*
 * 5.4: the bitmap is written first, so a crash leaves it one ahead, or two if a
 * failure (4.6) came with it.  With more something else is wrong.
 */
#define	MDC_MAXAHEAD	2

#define	MDC_BM_ST_STALE	0x2U		/* 5.2, byte 48, bit 1 */

static inline int
mdc_isparity(const struct mdc_geom *g)
{

	return g->level >= 4 && g->level <= 6;
}

/* md_array.c */
int	mdc_present(const struct mdc_array *, uint32_t, uint32_t);

/* md_raid5.c */
int		mdc_hole_due(const struct mdc_array *);
uint64_t	mdc_hole_first(const struct mdc_array *);

#endif /* !_MDCORE_IMPL_H_ */
