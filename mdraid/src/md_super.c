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

/* Position, checksum and checks of superblocks: the specification section 1. */

#include "mdcore_impl.h"

static const char *const mdc_errors[] = {
	[MDC_OK] = "ok",
	[MDC_E_SMALL] = "device too small",
	[MDC_E_BIG] = "device too large",
	[MDC_E_MAGIC] = "no superblock",
	[MDC_E_VERSION] = "unknown superblock version",
	[MDC_E_WHERE] = "superblock belongs to another position",
	[MDC_E_MAXDEV] = "role table too large",
	[MDC_E_CHECKSUM] = "wrong checksum",
	[MDC_E_FEATURE] = "unknown feature",
	[MDC_E_FEATCOMBO] = "contradictory features",
	[MDC_E_RESERVED] = "reserved bytes are not zero",
	[MDC_E_DATA] = "data area does not fit",
	[MDC_E_SIZE] = "used size does not fit the data area",
	[MDC_E_NROLES] = "bad number of roles",
	[MDC_E_BADLOG] = "bad block log does not fit",
	[MDC_E_LBS] = "bad logical block size",
	[MDC_E_ORDER] = "superblock in the other byte order",
	[MDC_E_ROLE] = "unknown role",
	[MDC_E_MISMATCH] = "member of another array",
	[MDC_E_STALE] = "out of date",
	[MDC_E_REPLACED] = "unused or incomplete replacement",
	[MDC_E_NOMEMBER] = "no usable member",
	[MDC_E_DUPROLE] = "two members have the same role",
	[MDC_E_DISAGREE] = "members contradict each other",
	[MDC_E_LEVEL] = "unsupported level",
	[MDC_E_LAYOUT] = "unsupported layout",
	[MDC_E_CHUNK] = "bad chunk size",
	[MDC_E_RESHAPE] = "reshape in progress",
	[MDC_E_AMBIGUOUS] = "RAID0 layout is not recorded",
	[MDC_E_MISSING] = "not enough members",
	[MDC_E_DIRTYDEGRADED] = "degraded and not in sync",
	[MDC_E_DEGRADED] = "degraded when it was assembled",
	[MDC_E_READONLY] = "opened read-only",
	[MDC_E_CLUSTERED] = "clustered array",
	[MDC_E_JOURNAL] = "array has a journal",
	[MDC_E_PPL] = "array has a partial parity log",
	[MDC_E_BITMAP] = "bitmap is not usable",
	[MDC_E_BITMAPVER] = "unsupported bitmap version",
	[MDC_E_BADBLOCKS] = "a member has bad blocks",
	[MDC_E_RECOVERY] = "a member is being rebuilt",
	[MDC_E_REPLACEMENT] = "a member is a replacement",
	[MDC_E_EVENTS] = "event count exhausted",
	[MDC_E_NOSPACE] = "too many roles",
	[MDC_E_RANGE] = "out of range",
	[MDC_E_UNREADABLE] = "no member has the data",
	[MDC_E_LASTCOPY] = "last copy of the data",
	[MDC_E_BROKEN] = "too many members have failed",
	[MDC_E_BUSY] = "update in progress",
};

const char *
mdc_strerror(enum mdc_error e)
{

	if ((unsigned)e >= MDC_NERRORS)
		return "?";
	return mdc_errors[e];
}

const char *
mdc_strversion(enum mdc_version v)
{

	switch (v) {
	case MDC_V10:
		return "1.0";
	case MDC_V11:
		return "1.1";
	case MDC_V12:
		return "1.2";
	case MDC_V090:
		return "0.90";
	default:
		return "?";
	}
}

/* 1.1: where a superblock of this version is on a device of this size. */
enum mdc_error
mdc_sb_position(enum mdc_version v, uint64_t devsize, uint64_t *sector)
{
	uint64_t need;

	if (devsize > MDC_MAXSECTORS)
		return MDC_E_BIG;

	switch (v) {
	case MDC_V11:
		*sector = 0;
		need = MDC_SBSECS;
		break;
	case MDC_V12:
		*sector = 8;
		need = 8 + MDC_SBSECS;
		break;
	case MDC_V10:
		/* 1.1: the superblock begins 16 to 23 sectors before the end. */
		need = 16;
		*sector = devsize < need ? 0 : (devsize - 16) & ~(uint64_t)7;
		break;
	case MDC_V090:
		/* 1.1: at 128 it is at 0, and there is no room for data. */
		need = 256;
		*sector = devsize < need ? 0 :
		    (devsize & ~(uint64_t)127) - 128;
		break;
	default:
		return MDC_E_VERSION;
	}
	return devsize < need ? MDC_E_SMALL : MDC_OK;
}

static uint32_t
mdc_fold(uint64_t sum)
{

	return (uint32_t)(((sum & UINT32_MAX) + (sum >> 32)) & UINT32_MAX);
}

static uint32_t
mdc_checksum1(const uint8_t *raw, uint32_t maxdev)
{
	uint32_t len = S1_ROLES + 2 * maxdev, i;
	uint64_t sum = 0;

	for (i = 0; i + 4 <= len; i += 4)
		if (i != S1_CHECKSUM)
			sum += mdc_le32(raw + i);
	if (i < len)
		sum += mdc_le16(raw + i);
	return mdc_fold(sum);
}

static uint32_t
mdc_checksum090(const uint8_t *raw, unsigned order)
{
	uint64_t sum = 0;
	unsigned i;

	for (i = 0; i < S0_WORDS; i++)
		if (i != S0_CHECKSUM)
			sum += mdc_word(raw, order, i);
	return mdc_fold(sum);
}

/* The checksum the block should have, 1.3 and 1.6. */
uint32_t
mdc_sb_checksum(const uint8_t *raw, const struct mdc_sb *sb)
{

	if (sb->version == MDC_V090)
		return mdc_checksum090(raw, sb->order);
	return mdc_checksum1(raw, sb->maxdev);
}

/* 1.6: some writers stored a 0.90 checksum folded to 16 bits. */
static uint32_t
mdc_fold16(uint32_t v)
{

	v = (v & 0xffff) + (v >> 16);
	return (v & 0xffff) + (v >> 16);
}

static int
mdc_allzero(const uint8_t *p, size_t len)
{

	while (len-- > 0)
		if (*p++ != 0)
			return 0;
	return 1;
}

/* What the descriptor at word d says, 1.5. */
static uint32_t
mdc_role090(const uint8_t *raw, const struct mdc_sb *sb, unsigned d)
{
	const uint32_t state = mdc_word(raw, sb->order, d + D0_STATE);
	const uint32_t role = mdc_word(raw, sb->order, d + D0_ROLE);

	if (state & D0_FAILED)
		return MDC_ROLE_FAILED;
	if ((state & D0_SYNC) && role < sb->nroles)
		return role;
	return MDC_ROLE_SPARE;
}

/* What the superblock says about the member with this number, 3.1 and 1.5. */
uint32_t
mdc_sb_role(const uint8_t *raw, const struct mdc_sb *sb, uint32_t number)
{

	if (sb->version != MDC_V090) {
		if (number >= sb->maxdev)
			return MDC_ROLE_SPARE;
		return mdc_le16(raw + S1_ROLES + (size_t)number * 2);
	}

	if (number >= MDC_MAXDEV090)
		return MDC_ROLE_SPARE;
	return mdc_role090(raw, sb, S0_DISKS + number * S0_DISKWORDS);
}

static enum mdc_error
mdc_features1(const struct mdc_sb *sb)
{
	uint32_t f = sb->features;

	if (f & ~MDC_F_ALL)
		return MDC_E_FEATURE;
	/* 1.4 items 12 and 13. */
	if ((f & MDC_F_RAID0_LAYOUT) && sb->level != 0)
		return MDC_E_FEATCOMBO;
	if ((f & MDC_F_PPL) && (f & MDC_F_MULTIPPL))
		return MDC_E_FEATCOMBO;
	if ((f & (MDC_F_PPL | MDC_F_MULTIPPL)) &&
	    (f & (MDC_F_BITMAP | MDC_F_JOURNAL)))
		return MDC_E_FEATCOMBO;
	/* 7.3: no array has this bit without the other. */
	if ((f & MDC_F_RECOVERY_BITMAP) && !(f & MDC_F_RECOVERY))
		return MDC_E_FEATCOMBO;
	return MDC_OK;
}

/* 1.4 item 11, and the log must not lie on anything else. */
static enum mdc_error
mdc_badlog_check(const struct mdc_sb *sb, uint64_t devsize)
{
	uint64_t pos;

	if (sb->bb_off == 0 || sb->bb_secs == 0 || sb->bb_secs > 8 ||
	    sb->bb_shift >= 64)
		return MDC_E_BADLOG;
	if (mdc_rel(sb->sector, sb->bb_off, &pos) || pos >= devsize ||
	    sb->bb_secs > devsize - pos)
		return MDC_E_BADLOG;
	if (mdc_overlap(pos, sb->bb_secs, sb->sector, sb->sbsecs) ||
	    mdc_overlap(pos, sb->bb_secs, sb->data_offset, sb->data_size))
		return MDC_E_BADLOG;
	return MDC_OK;
}

/* Everything that is just taken over, 1.2. */
static void
mdc_fields1(const uint8_t *raw, struct mdc_sb *sb)
{

	sb->features = mdc_le32(raw + S1_FEATURES);
	memcpy(sb->uuid, raw + S1_UUID, sizeof(sb->uuid));
	memcpy(sb->name, raw + S1_NAME, sizeof(sb->name) - 1);
	sb->ctime = mdc_le64(raw + S1_CTIME);
	sb->level = mdc_s32(mdc_le32(raw + S1_LEVEL));
	sb->layout = mdc_le32(raw + S1_LAYOUT);
	sb->size = mdc_le64(raw + S1_SIZE);
	sb->chunk = mdc_le32(raw + S1_CHUNK);
	sb->nroles = mdc_le32(raw + S1_NROLES);
	sb->bitmap_off = mdc_s32(mdc_le32(raw + S1_BITMAP));
	sb->data_offset = mdc_le64(raw + S1_DATAOFF);
	sb->data_size = mdc_le64(raw + S1_DATASIZE);
	sb->recovery = mdc_le64(raw + S1_RECOVERY);
	sb->number = mdc_le32(raw + S1_NUMBER);
	memcpy(sb->dev_uuid, raw + S1_DEVUUID, sizeof(sb->dev_uuid));
	sb->flags = raw[S1_FLAGS];
	sb->bb_shift = raw[S1_BBSHIFT];
	sb->bb_secs = mdc_le16(raw + S1_BBSECS);
	sb->bb_off = mdc_s32(mdc_le32(raw + S1_BBOFF));
	sb->utime = mdc_le64(raw + S1_UTIME);
	sb->events = mdc_le64(raw + S1_EVENTS);
	sb->resync = mdc_le64(raw + S1_RESYNC);
	sb->lbs = mdc_le32(raw + S1_LBS);
}

/* Is the data where it can be, on the device and clear of the superblock? */
static enum mdc_error
mdc_area1(const uint8_t *raw, uint64_t devsize, uint32_t lbs,
    struct mdc_sb *sb)
{
	uint64_t end, newoff;
	uint32_t len;

	/* 1.4 items 7 to 9; what 4.3 item 2 calls the length written. */
	len = S1_ROLES + 2 * sb->maxdev;
	sb->sbsecs = ((len + lbs - 1) & ~(lbs - 1)) / MDC_SECTOR;
	if (sb->data_size < MDC_MINDATA ||
	    mdc_add(sb->data_offset, sb->data_size, &end))
		return MDC_E_DATA;
	if (sb->version == MDC_V10) {
		if (end > sb->sector)
			return MDC_E_DATA;
	} else {
		if (sb->data_offset < sb->sector + sb->sbsecs || end > devsize)
			return MDC_E_DATA;
		if ((sb->features & MDC_F_NEWOFFSET) &&
		    (mdc_rel(sb->data_offset,
		    mdc_s32(mdc_le32(raw + S1_NEWOFFSET)), &newoff) ||
		    newoff < sb->sector + sb->sbsecs))
			return MDC_E_DATA;
	}
	/* Linear and RAID0 do not use it, 1.4 item 10. */
	if (sb->level != 0 && sb->level != -1 && sb->size > sb->data_size)
		return MDC_E_SIZE;
	return MDC_OK;
}

static enum mdc_error
mdc_decode1(const uint8_t *raw, uint64_t devsize, uint32_t lbs,
    struct mdc_sb *sb)
{
	enum mdc_error error;

	if (mdc_le32(raw + S1_MAGIC) != MDC_MAGIC)
		return MDC_E_MAGIC;
	if (mdc_le32(raw + S1_MAJOR) != 1)
		return MDC_E_VERSION;
	if (mdc_le64(raw + S1_SUPEROFF) != sb->sector)
		return MDC_E_WHERE;
	sb->maxdev = mdc_le32(raw + S1_MAXDEV);
	if (sb->maxdev > MDC_MAXDEV)
		return MDC_E_MAXDEV;
	sb->checksum = mdc_le32(raw + S1_CHECKSUM);
	if (sb->checksum != mdc_checksum1(raw, sb->maxdev))
		return MDC_E_CHECKSUM;

	mdc_fields1(raw, sb);
	if ((error = mdc_features1(sb)) != MDC_OK)
		return error;
	if (!mdc_allzero(raw + S1_PAD0, 4) ||
	    !mdc_allzero(raw + S1_PAD1, S1_ROLES - S1_PAD1))
		return MDC_E_RESERVED;
	if (sb->nroles == 0 || sb->nroles > sb->maxdev)
		return MDC_E_NROLES;
	if (sb->lbs != 0 && (sb->lbs < MDC_SECTOR || !mdc_pow2(sb->lbs)))
		return MDC_E_LBS;

	if ((error = mdc_area1(raw, devsize, lbs, sb)) != MDC_OK)
		return error;
	if (sb->features & MDC_F_BADBLOCKS)
		if ((error = mdc_badlog_check(sb, devsize)) != MDC_OK)
			return error;

	/* 3.1: roles in the gap may be marks of other kernels. */
	sb->role = mdc_sb_role(raw, sb, sb->number);
	if (sb->role >= sb->nroles && sb->role < MDC_ROLE_JOURNAL)
		return MDC_E_ROLE;
	if (sb->role == MDC_ROLE_JOURNAL && !(sb->features & MDC_F_JOURNAL))
		return MDC_E_ROLE;
	return MDC_OK;
}

static enum mdc_error
mdc_decode090(const uint8_t *raw, unsigned orders, struct mdc_sb *sb)
{
	uint32_t v, state;
	unsigned i, o;

	if (mdc_word(raw, MDC_ORDER_LE, S0_MAGIC) == MDC_MAGIC)
		o = MDC_ORDER_LE;
	else if (mdc_word(raw, MDC_ORDER_BE, S0_MAGIC) == MDC_MAGIC)
		o = MDC_ORDER_BE;
	else
		return MDC_E_MAGIC;
	sb->order = o;
	if ((orders & o) == 0)
		return MDC_E_ORDER;
	v = mdc_word(raw, o, S0_MINOR);
	if (mdc_word(raw, o, S0_MAJOR) != 0 || (v != 90 && v != 91))
		return MDC_E_VERSION;
	if (v == 91)
		sb->features |= MDC_F_RESHAPE;
	sb->checksum = mdc_word(raw, o, S0_CHECKSUM);
	if (mdc_fold16(sb->checksum) != mdc_fold16(mdc_checksum090(raw, o)))
		return MDC_E_CHECKSUM;

	sb->maxdev = MDC_MAXDEV090;
	sb->nroles = mdc_word(raw, o, S0_NROLES);
	if (sb->nroles == 0 || sb->nroles > MDC_MAXDEV090)
		return MDC_E_NROLES;
	/* The words of the UUID are shown in the order mdadm prints them. */
	mdc_putword(sb->uuid, o, 0, mdc_word(raw, o, S0_UUID0));
	for (i = 0; i < 3; i++)
		mdc_putword(sb->uuid, o, i + 1,
		    mdc_word(raw, o, S0_UUID1 + i));
	sb->ctime = mdc_word(raw, o, S0_CTIME);
	sb->utime = mdc_word(raw, o, S0_UTIME);
	sb->level = mdc_s32(mdc_word(raw, o, S0_LEVEL));
	sb->layout = mdc_word(raw, o, S0_LAYOUT);
	v = mdc_word(raw, o, S0_CHUNK);
	if (v % MDC_SECTOR != 0)
		return MDC_E_CHUNK;
	sb->chunk = v / MDC_SECTOR;
	sb->size = (uint64_t)mdc_word(raw, o, S0_SIZE) * 2;
	sb->data_offset = 0;
	sb->data_size = sb->sector;
	sb->sbsecs = MDC_SBSECS;
	if (sb->level >= 1 && sb->size > sb->data_size)
		return MDC_E_SIZE;

	/* 3.5: the position counts only if recorded by the last update. */
	sb->events = mdc_word64(raw, o, S0_EVENTS);
	v = mdc_word(raw, o, S0_STATE);
	if (v & S0_ST_CLEAN)
		sb->resync = MDC_INSYNC;
	else if (mdc_word64(raw, o, S0_CPEVENTS) == sb->events &&
	    mdc_word(raw, o, S0_RESYNC) != UINT32_MAX)
		sb->resync = mdc_word(raw, o, S0_RESYNC);
	else
		sb->resync = 0;
	if (v & S0_ST_BITMAP) {
		sb->features |= MDC_F_BITMAP;
		sb->bitmap_off = MDC_BM090_OFF;
	}
	if (v & S0_ST_CLUSTERED)
		sb->features |= MDC_F_CLUSTERED;

	/* The member's own descriptor. */
	sb->number = mdc_word(raw, o, S0_THIS + D0_NUMBER);
	if (sb->number >= MDC_MAXDEV090)
		return MDC_E_ROLE;
	state = mdc_word(raw, o, S0_THIS + D0_STATE);
	if (state & D0_JOURNAL)
		return MDC_E_ROLE;
	if (state & D0_WRITEMOSTLY)
		sb->flags |= MDC_DF_WRITEMOSTLY;
	sb->role = mdc_role090(raw, sb, S0_THIS);
	return MDC_OK;
}

/*
 * Decode and check the MDC_SBSIZE bytes read at mdc_sb_position().  lbs is
 * the logical block size of the device in bytes, orders the byte orders to
 * accept in 0.90.  The fields filled so far are left in *sb on error, for
 * display only.
 */
enum mdc_error
mdc_sb_decode(const uint8_t *raw, enum mdc_version v, uint64_t devsize,
    uint32_t lbs, unsigned orders, struct mdc_sb *sb)
{
	enum mdc_error error;

	memset(sb, 0, sizeof(*sb));
	sb->version = v;
	sb->role = MDC_ROLE_SPARE;
	if (lbs < MDC_SECTOR || lbs > MDC_SBSIZE || !mdc_pow2(lbs))
		return MDC_E_LBS;
	if ((error = mdc_sb_position(v, devsize, &sb->sector)) != MDC_OK)
		return error;
	if (v == MDC_V090)
		return mdc_decode090(raw, orders, sb);
	return mdc_decode1(raw, devsize, lbs, sb);
}

/*
 * 1.1: of two valid superblocks on one device, the one of the array created
 * later counts.  Only 1.x records more than seconds.
 */
int
mdc_sb_newer(const struct mdc_sb *a, const struct mdc_sb *b)
{
	const uint64_t mask = ((uint64_t)1 << 40) - 1;
	uint64_t sa = a->ctime & mask, sb = b->ctime & mask;

	if (sa != sb)
		return sa > sb;
	return a->ctime >> 40 > b->ctime >> 40;
}

/*
 * 3.2: two members belong together if this gives the same for both.  It does
 * not refer to the superblock, which may be gone when the next one comes.
 */
void
mdc_identify(const uint8_t *raw, const struct mdc_sb *sb,
    struct mdc_identity *id)
{
	uint8_t *p = id->bytes;

	memset(id, 0, sizeof(*id));
	mdc_put32(p, (uint32_t)sb->version);
	mdc_put32(p + 4, (uint32_t)sb->order);
	p += 8;
	if (sb->version == MDC_V090) {
		memcpy(p, raw, S0_NCONST * 4);
		memset(p + S0_NDISKS * 4, 0, 4);
		return;
	}
	memcpy(p, sb->uuid, sizeof(sb->uuid));
	mdc_put32(p + 16, (uint32_t)sb->level);
	mdc_put32(p + 20, sb->layout);
	mdc_put32(p + 24, sb->chunk);
}

int
mdc_same_array(const uint8_t *raw, const struct mdc_sb *sb,
    const struct mdc_identity *id)
{
	struct mdc_identity mine;

	mdc_identify(raw, sb, &mine);
	return memcmp(&mine, id, sizeof(mine)) == 0;
}

/*
 * 3.2: a device of the array.  Format 0.90 has only the numbers that Linux has
 * given it, but its place in the array can change.
 */
void
mdc_device(const uint8_t *raw, const struct mdc_sb *sb, struct mdc_devid *id)
{

	memset(id, 0, sizeof(*id));
	if (sb->version == MDC_V090) {
		mdc_put32(id->bytes, mdc_word(raw, sb->order,
		    S0_THIS + D0_MAJOR));
		mdc_put32(id->bytes + 4, mdc_word(raw, sb->order,
		    S0_THIS + D0_MINOR));
	} else
		memcpy(id->bytes, sb->dev_uuid, sizeof(sb->dev_uuid));
}
