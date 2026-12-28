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

/* The write-intent bitmap and the bad block log: the specification section 5. */

#include "mdcore_impl.h"

/* Byte offsets, 5.2. */
#define	BM_MAGIC	0
#define	BM_VERSION	4
#define	BM_UUID		8
#define	BM_EVENTS	24
#define	BM_CLEARED	32
#define	BM_COVERED	40
#define	BM_STATE	48
#define	BM_CHUNK	52
#define	BM_PERIOD	56
#define	BM_BEHIND	60
#define	BM_RESERVED	64

/* An entry of the bad block log, 5.6: position and length. */
#define	BB_LENBITS	10
#define	BB_LENMASK	0x3ffU

#define	BM_THEMAGIC	0x6d746962U
#define	BM_ST_WRITEERR	0x4U		/* byte 48, bit 2 */
#define	BM_MAXBEHIND	16383U		/* 5.5 */

/*
 * 5.5: decode the superblock of a bitmap and say whether it is usable.  Only
 * version 4 is.  Version 3 has the bits in the order of a host we do not know.
 */
enum mdc_error
mdc_bitmap_decode(const uint8_t *p, const struct mdc_sb *sb,
    struct mdc_bitmap *bm)
{
	uint32_t chunk;

	memset(bm, 0, sizeof(*bm));
	if (mdc_le32(p + BM_MAGIC) != BM_THEMAGIC)
		return MDC_E_BITMAP;
	bm->version = mdc_le32(p + BM_VERSION);
	if (bm->version != 4)
		return MDC_E_BITMAPVER;
	bm->events = mdc_le64(p + BM_EVENTS);
	bm->events_cleared = mdc_le64(p + BM_CLEARED);
	bm->covered = mdc_le64(p + BM_COVERED);
	bm->state = mdc_le32(p + BM_STATE);
	bm->reserved = mdc_le32(p + BM_RESERVED);
	chunk = mdc_le32(p + BM_CHUNK);
	if (chunk < MDC_SECTOR || !mdc_pow2(chunk))
		return MDC_E_BITMAP;
	bm->chunk = chunk / MDC_SECTOR;
	if (mdc_le32(p + BM_PERIOD) == 0 || mdc_le32(p + BM_BEHIND) > BM_MAXBEHIND)
		return MDC_E_BITMAP;
	if (memcmp(p + BM_UUID, sb->uuid, sizeof(sb->uuid)) != 0)
		return MDC_E_BITMAP;
	if (bm->state & BM_ST_WRITEERR)
		return MDC_E_BITMAP;
	return MDC_OK;
}

/* 5.3 */
uint64_t
mdc_bitmap_nbits(uint64_t covered, uint32_t chunk)
{

	return covered / chunk + (covered % chunk != 0);
}

/*
 * Does the bitmap lie inside the member, clear of everything else?  covered
 * is the number of sectors the array really needs, not what is stored.
 */
enum mdc_error
mdc_bitmap_fits(const struct mdc_sb *sb, const struct mdc_bitmap *bm,
    uint64_t covered, uint64_t devsize)
{
	uint64_t pos, bytes, secs, bb;

	if (mdc_rel(sb->sector, sb->bitmap_off, &pos) || pos >= devsize)
		return MDC_E_BITMAP;
	bytes = MDC_BMSBSIZE + (mdc_bitmap_nbits(covered, bm->chunk) + 7) / 8;
	secs = (bytes + MDC_SECTOR - 1) / MDC_SECTOR;
	if (bm->reserved != 0 && secs > bm->reserved)
		return MDC_E_BITMAP;
	if (secs > devsize - pos)
		return MDC_E_BITMAP;
	if (sb->version == MDC_V090 && secs > MDC_BM090_SECS)
		return MDC_E_BITMAP;
	if (mdc_overlap(pos, secs, sb->sector, sb->sbsecs) ||
	    mdc_overlap(pos, secs, sb->data_offset, sb->data_size))
		return MDC_E_BITMAP;
	/* mdc_sb_decode() has checked the position of the log. */
	if ((sb->features & MDC_F_BADBLOCKS) &&
	    !mdc_rel(sb->sector, sb->bb_off, &bb) &&
	    mdc_overlap(pos, secs, bb, sb->bb_secs))
		return MDC_E_BITMAP;
	return MDC_OK;
}

/*
 * Bit k of a bitmap of which len bytes were read, its superblock included.
 * A bit that was not read counts as set.
 */
int
mdc_bitmap_test(const uint8_t *p, size_t len, uint64_t k)
{

	if (len < MDC_BMSBSIZE || k / 8 >= len - MDC_BMSBSIZE)
		return 1;
	return (p[MDC_BMSBSIZE + (size_t)(k / 8)] >> (k % 8)) & 1;
}

/*
 * 5.6: entry i as a range of sectors from the start of the member.  Returns
 * zero at the end of the list.  A length of zero means that the entry covers
 * nothing that exists.
 */
int
mdc_badlog_entry(const uint8_t *log, const struct mdc_sb *sb, unsigned i,
    uint64_t *start, uint64_t *len)
{
	uint64_t e, s, n;

	if (i >= sb->bb_secs * (MDC_SECTOR / 8))
		return 0;
	e = mdc_le64(log + (size_t)i * 8);
	if (e == UINT64_MAX)
		return 0;
	s = e >> BB_LENBITS;
	n = e & BB_LENMASK;
	*start = 0;
	*len = 0;
	if (s > UINT64_MAX >> sb->bb_shift)
		return 1;
	*start = s << sb->bb_shift;
	if (n > UINT64_MAX >> sb->bb_shift)
		*len = UINT64_MAX - *start;
	else
		*len = n << sb->bb_shift;
	if (*len > UINT64_MAX - *start)
		*len = UINT64_MAX - *start;
	return 1;
}

/* How many of the len sectors at sector of the member are good? */
uint64_t
mdc_badlog_good(const uint8_t *log, const struct mdc_sb *sb, uint64_t sector,
    uint64_t len)
{
	uint64_t s, n;
	unsigned i;

	for (i = 0; mdc_badlog_entry(log, sb, i, &s, &n); i++) {
		if (n == 0 || s + n <= sector)
			continue;
		if (s <= sector)
			return 0;
		if (s - sector < len)
			len = s - sector;
	}
	return len;
}
