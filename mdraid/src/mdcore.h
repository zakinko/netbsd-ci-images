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

#ifndef _MDCORE_H_
#define	_MDCORE_H_

/*
 * The part of Linux MD RAID that does not depend on the operating system:
 * reading, checking, assembling and updating superblocks, and the placement
 * of data.  Section numbers in the comments refer to the specification.
 *
 * Nothing here does I/O, allocates memory or sleeps, and there is no global
 * state.  The caller reads the blocks, provides all storage, and performs the
 * writes this code asks for.
 *
 * Locking: functions that take a "const struct mdc_array *" only read it, and
 * any number of them may run at the same time.  They must not run at the same
 * time as one that takes it without const: mdc_assemble(), mdc_join(),
 * mdc_lost(), mdc_allow_degraded(), mdc_read_only(), and those of md_update.c
 * except mdc_settled().  An mdc_r5op belongs to one caller at a time, and a
 * queue needs a lock of its own.  mdc_map(), mdc_unmap(), mdc_parity() and
 * mdc_qexp() need only the geometry, which does not change after assembly, and
 * no lock at all.  Neither does mdc_rebuild(), which works on buffers.
 */

#if defined(_KERNEL) || defined(_STANDALONE)
#include <sys/types.h>
#include <sys/stdint.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

#define	MDC_SECTOR	512U		/* section 0 */
#define	MDC_SBSIZE	4096U		/* 1.1 */
#define	MDC_SBSECS	(MDC_SBSIZE / MDC_SECTOR)
#define	MDC_MAXDEV	1920U		/* 1.3 */
#define	MDC_MAXDEV090	27U		/* 1.5 */
#define	MDC_BMSBSIZE	256U		/* 5.2 */
#define	MDC_BBSIZE	4096U		/* 8 sectors, 1.4 item 11 */
#define	MDC_INSYNC	UINT64_MAX	/* byte 208 */

/*
 * Limits of this implementation, not of the format.  A device or an array
 * whose size in bytes does not fit in a signed 64-bit offset is refused, and
 * so is a RAID10 that keeps more than this many copies.
 */
#define	MDC_MAXSECTORS	(((uint64_t)1 << 54) - 1)
#define	MDC_MAXCOPIES	16U

/* In the order the search in 1.1 suggests. */
enum mdc_version {
	MDC_V11,
	MDC_V12,
	MDC_V10,
	MDC_V090,
	MDC_NVERSIONS
};

/* Feature bits, section 2. */
#define	MDC_F_BITMAP		0x0001U
#define	MDC_F_RECOVERY		0x0002U
#define	MDC_F_RESHAPE		0x0004U
#define	MDC_F_BADBLOCKS		0x0008U
#define	MDC_F_REPLACEMENT	0x0010U
#define	MDC_F_RESHAPE_BACK	0x0020U
#define	MDC_F_NEWOFFSET		0x0040U
#define	MDC_F_RECOVERY_BITMAP	0x0080U
#define	MDC_F_CLUSTERED		0x0100U
#define	MDC_F_JOURNAL		0x0200U
#define	MDC_F_PPL		0x0400U
#define	MDC_F_MULTIPPL		0x0800U
#define	MDC_F_RAID0_LAYOUT	0x1000U
#define	MDC_F_ALL		0x1fffU

/* Role values, 3.1. */
#define	MDC_ROLE_JOURNAL	0xfffdU
#define	MDC_ROLE_FAILED		0xfffeU
#define	MDC_ROLE_SPARE		0xffffU

/* Byte orders of 0.90 the caller is willing to take, 1.5. */
#define	MDC_ORDER_LE		0x1U
#define	MDC_ORDER_BE		0x2U

#define	MDC_DF_WRITEMOSTLY	0x1U	/* byte 184 */

enum mdc_error {
	MDC_OK = 0,
	/* One member. */
	MDC_E_SMALL,		/* device too small for a superblock */
	MDC_E_BIG,		/* device larger than MDC_MAXSECTORS */
	MDC_E_MAGIC,
	MDC_E_VERSION,
	MDC_E_WHERE,		/* super_offset does not match */
	MDC_E_MAXDEV,
	MDC_E_CHECKSUM,
	MDC_E_FEATURE,		/* unknown feature bit */
	MDC_E_FEATCOMBO,	/* known bits that do not go together */
	MDC_E_RESERVED,		/* reserved bytes not zero */
	MDC_E_DATA,		/* data area too small or misplaced */
	MDC_E_SIZE,		/* used size zero or past the data area */
	MDC_E_NROLES,
	MDC_E_BADLOG,		/* bad block log misplaced */
	MDC_E_LBS,		/* logical block size */
	MDC_E_ORDER,		/* 0.90 in the other byte order */
	MDC_E_ROLE,		/* role without a meaning to us */
	MDC_E_MISMATCH,		/* belongs to another array */
	MDC_E_STALE,
	MDC_E_REPLACED,		/* replacement that is not usable */
	/* The array. */
	MDC_E_NOMEMBER,
	MDC_E_DUPROLE,
	MDC_E_DISAGREE,		/* equal event counts, different facts */
	MDC_E_LEVEL,
	MDC_E_LAYOUT,
	MDC_E_CHUNK,
	MDC_E_RESHAPE,
	MDC_E_AMBIGUOUS,	/* RAID0 without a layout */
	MDC_E_MISSING,		/* not enough members */
	MDC_E_DIRTYDEGRADED,
	MDC_E_DEGRADED,		/* written only if asked for */
	MDC_E_READONLY,		/* the caller does not want to write */
	MDC_E_CLUSTERED,
	MDC_E_JOURNAL,
	MDC_E_PPL,
	MDC_E_BITMAP,		/* bitmap unread, invalid or misplaced */
	MDC_E_BITMAPVER,
	MDC_E_BADBLOCKS,	/* there are bad blocks */
	MDC_E_RECOVERY,		/* a member is being rebuilt */
	MDC_E_REPLACEMENT,
	MDC_E_EVENTS,		/* event count exhausted */
	MDC_E_NOSPACE,		/* caller's table is too small */
	/* Requests. */
	MDC_E_RANGE,
	MDC_E_UNREADABLE,	/* no single member can supply the data */
	MDC_E_LASTCOPY,		/* failing it would lose data */
	MDC_E_BROKEN,		/* too many failures; no more updates */
	MDC_E_BUSY,		/* an update is in progress */
	MDC_NERRORS
};

/* What the members of one array have in common, 3.2. */
struct mdc_identity {
	uint8_t		bytes[136];
};

/* What tells a member from the others, whatever name it is found under. */
struct mdc_devid {
	uint8_t		bytes[16];
};

/* A decoded superblock.  Sizes and positions are in sectors. */
struct mdc_sb {
	enum mdc_version version;
	unsigned	order;		/* MDC_ORDER_*, 0.90 only */
	uint8_t		uuid[16];
	uint8_t		dev_uuid[16];	/* 1.x */
	uint8_t		name[33];	/* 1.x, terminated */
	uint64_t	ctime;		/* as stored */
	uint64_t	utime;
	int32_t		level;
	uint32_t	layout;
	uint32_t	chunk;
	uint32_t	nroles;
	uint64_t	size;		/* used of each member; 0: all */
	uint64_t	events;
	uint64_t	resync;		/* MDC_INSYNC or position, 3.5 */
	uint32_t	features;	/* 0.90 state is mapped to these */
	uint32_t	maxdev;
	uint32_t	lbs;		/* bytes; 0 unknown */
	uint32_t	checksum;
	int32_t		bitmap_off;
	/* About the member. */
	uint64_t	sector;		/* of the superblock */
	uint32_t	sbsecs;		/* sectors an update writes */
	uint64_t	data_offset;
	uint64_t	data_size;
	uint64_t	recovery;	/* with MDC_F_RECOVERY */
	uint32_t	number;		/* member number */
	uint32_t	role;		/* own opinion: < nroles or MDC_ROLE_* */
	uint32_t	flags;		/* MDC_DF_* */
	int32_t		bb_off;
	uint32_t	bb_secs;
	uint32_t	bb_shift;
};

enum mdc_mstate {
	MDC_M_REFUSED,		/* refused says why */
	MDC_M_ACTIVE,		/* in sync */
	MDC_M_RECOVERING,	/* has the role, is not in sync */
	MDC_M_SPARE,
	MDC_M_FAILED
};

/* One member device.  The caller fills the first part. */
struct mdc_member {
	uint8_t		*raw;		/* MDC_SBSIZE bytes, updated in place */
	const uint8_t	*bitmap;	/* MDC_BMSBSIZE bytes or NULL */
	const uint8_t	*badlog;	/* sb.bb_secs sectors or NULL */
	uint64_t	devsize;	/* sectors */
	struct mdc_sb	sb;		/* from mdc_sb_decode() */
	enum mdc_error	why;		/* its result */
	/* Results of mdc_assemble(). */
	enum mdc_mstate	state;
	enum mdc_error	refused;	/* the reason for MDC_M_REFUSED */
	uint32_t	role;
	uint8_t		lag;		/* missed the last update */
	uint8_t		nowrite;	/* spare that we leave alone */
	uint8_t		failing;	/* failed since assembly */
	uint8_t		used;		/* private to mdc_join() */
	uint8_t		asked;		/* private to mdc_work() */
};

#define	MDC_NOMEMBER	UINT32_MAX

/* Per role, provided by the caller. */
struct mdc_role {
	uint32_t	member;		/* index or MDC_NOMEMBER */
	/* The rest is for linear and RAID0. */
	uint32_t	zwidth;		/* members in zone */
	uint64_t	size;		/* data sectors contributed */
	uint64_t	start;		/* linear: first array sector */
	uint64_t	zstart;		/* first array chunk of zone */
	uint64_t	zrow;		/* first row of zone */
};

/* Placement of data, section 6. */
struct mdc_geom {
	int32_t		level;
	uint32_t	layout;
	uint32_t	chunk;
	uint32_t	n;
	uint32_t	ndata;		/* data chunks in a row, 4/5/6 */
	uint32_t	near, far;	/* RAID10 */
	uint32_t	offset;
	uint32_t	setwidth, nsets;
	uint64_t	farrows;	/* rows from one far copy to the next */
	uint64_t	rows;		/* per member */
	uint64_t	chunks;		/* in the array */
	uint64_t	sectors;	/* size of the array */
	uint32_t	nzones;		/* RAID0 */
	struct mdc_role	*roles;
};

enum mdc_kind {
	MDC_UNUSED,
	MDC_DATA,
	MDC_PARITY_P,
	MDC_PARITY_Q
};

struct mdc_unmapped {
	enum mdc_kind	kind;
	uint64_t	sector;		/* in the array, MDC_DATA */
	uint32_t	copy;
	uint64_t	row;		/* 4/5/6 */
};

/* How much the bitmap says after an unclean stop, 5.5. */
enum mdc_bitmap_state {
	MDC_BM_NONE,
	MDC_BM_UNUSABLE,
	MDC_BM_STALE,		/* take every bit for set */
	MDC_BM_CURRENT
};

struct mdc_bitmap {
	uint32_t	version;
	uint32_t	state;
	uint64_t	events;
	uint64_t	events_cleared;
	uint64_t	covered;	/* sectors, as stored */
	uint32_t	chunk;		/* sectors */
	uint32_t	reserved;	/* sectors, 0 unknown */
};

/* What mdc_work() wants. */
enum mdc_work {
	MDC_W_NOTHING,
	MDC_W_FLUSH,
	MDC_W_WRITE
};

/*
 * RAID5: a resync does not stop at data that cannot be read.  It remembers so
 * many places of MDC_HOLE sectors of a member, and stops only at the next.
 */
#define	MDC_HOLE	8U
#define	MDC_MAXHOLES	64U

/*
 * The caller may read geom, size, lbs, events and the two verdicts.  For the
 * rest there are functions, so that the rules stay in one place.
 */
struct mdc_array {
	struct mdc_member *members;
	unsigned	nmembers;
	struct mdc_role	*roles;
	uint32_t	ref;		/* the reference at assembly, 3.3 */
	uint32_t	source;		/* RAID1: read where copies may differ */
	struct mdc_geom	geom;
	enum mdc_error	readv;		/* MDC_OK: may be read */
	enum mdc_error	writev;		/* MDC_OK: may be written */
	uint32_t	missing;	/* roles without an in-sync member */
	uint32_t	lbs;
	uint64_t	size;		/* used of each member */
	uint64_t	events;
	uint64_t	resync;		/* in-memory position, MDC_INSYNC */
	enum mdc_bitmap_state bitmap;
	uint64_t	bitmap_events;	/* highest on any member */
	uint8_t		started;	/* a write has been prepared for */
	uint8_t		dirty;
	uint8_t		broken;		/* nothing may be written any more */
	uint8_t		closed;		/* no more members can join */
	/* Private to md_update.c. */
	uint64_t	ondisk;		/* resync position on disk */
	uint64_t	target;		/* the same, being written */
	uint64_t	now;
	unsigned	rounds;		/* left, including the current one */
	uint8_t		catchup;	/* current round is for laggards */
	uint8_t		mixed;		/* members say different things */
	uint8_t		again;		/* a member failed in this round */
	enum mdc_work	work;		/* what the caller is doing */
	uint64_t	askpos;
	uint8_t		askdirty, askclean, askresync;
	uint8_t		flushed;	/* since the last question */
	uint8_t		untold;		/* the last copy could not do it */
	/* Private to md_raid5.c. */
	uint64_t	scan;		/* the resync has come here */
	uint64_t	scanend;	/* its last step goes to here */
	uint64_t	slow;		/* go in steps of MDC_HOLE to here */
	uint32_t	nholes;
	uint64_t	holes[MDC_MAXHOLES];	/* sorted, see HOLE_AGAIN */
};

/* md_super.c */
const char	*mdc_strerror(enum mdc_error);
const char	*mdc_strversion(enum mdc_version);
enum mdc_error	mdc_sb_position(enum mdc_version, uint64_t, uint64_t *);
enum mdc_error	mdc_sb_decode(const uint8_t *, enum mdc_version, uint64_t,
		    uint32_t, unsigned, struct mdc_sb *);
uint32_t	mdc_sb_checksum(const uint8_t *, const struct mdc_sb *);
uint32_t	mdc_sb_role(const uint8_t *, const struct mdc_sb *, uint32_t);
int		mdc_sb_newer(const struct mdc_sb *, const struct mdc_sb *);
void		mdc_identify(const uint8_t *, const struct mdc_sb *,
		    struct mdc_identity *);
int		mdc_same_array(const uint8_t *, const struct mdc_sb *,
		    const struct mdc_identity *);
void		mdc_device(const uint8_t *, const struct mdc_sb *,
		    struct mdc_devid *);

/* md_bitmap.c */
enum mdc_error	mdc_bitmap_decode(const uint8_t *, const struct mdc_sb *,
		    struct mdc_bitmap *);
enum mdc_error	mdc_bitmap_fits(const struct mdc_sb *,
		    const struct mdc_bitmap *, uint64_t, uint64_t);
uint64_t	mdc_bitmap_nbits(uint64_t, uint32_t);
int		mdc_bitmap_test(const uint8_t *, size_t, uint64_t);
int		mdc_badlog_entry(const uint8_t *, const struct mdc_sb *,
		    unsigned, uint64_t *, uint64_t *);
uint64_t	mdc_badlog_good(const uint8_t *, const struct mdc_sb *,
		    uint64_t, uint64_t);

/* md_layout.c */
enum mdc_error	mdc_geom_init(struct mdc_geom *, int32_t, uint32_t, uint32_t,
		    uint32_t, uint64_t, int, struct mdc_role *);
uint32_t	mdc_ncopies(const struct mdc_geom *);
enum mdc_error	mdc_map(const struct mdc_geom *, uint64_t, uint32_t,
		    uint32_t *, uint64_t *, uint64_t *);
enum mdc_error	mdc_unmap(const struct mdc_geom *, uint32_t, uint64_t,
		    struct mdc_unmapped *);
void		mdc_parity(const struct mdc_geom *, uint64_t, uint32_t *,
		    uint32_t *);
uint32_t	mdc_qexp(const struct mdc_geom *, uint64_t, uint32_t);

/* md_array.c */
enum mdc_error	mdc_assemble(struct mdc_array *, struct mdc_member *, unsigned,
		    struct mdc_role *, unsigned);
enum mdc_error	mdc_read_map(const struct mdc_array *, uint64_t, uint64_t,
		    uint32_t *, uint64_t *, uint64_t *);
enum mdc_error	mdc_join(struct mdc_array *, unsigned);
enum mdc_error	mdc_lost(struct mdc_array *, uint32_t);
uint32_t	mdc_resync_source(const struct mdc_array *);
int		mdc_shown(const struct mdc_array *, uint32_t);
uint64_t	mdc_sync_end(const struct mdc_array *);
uint64_t	mdc_position(const struct mdc_array *);
int		mdc_insync(const struct mdc_array *);
int		mdc_resyncing(const struct mdc_array *);
uint32_t	mdc_unreadable(const struct mdc_array *);
int		mdc_alive(const struct mdc_array *);
int		mdc_writable(const struct mdc_array *);
const struct mdc_member *mdc_role_member(const struct mdc_array *, uint32_t);
int		mdc_enough(const struct mdc_array *, uint32_t);
void		mdc_allow_degraded(struct mdc_array *);
void		mdc_read_only(struct mdc_array *);

/* md_stripe.c */
enum mdc_error	mdc_row_map(const struct mdc_array *, uint64_t, uint64_t,
		    uint32_t *, uint64_t *, uint64_t *, uint64_t *);
enum mdc_error	mdc_role_map(const struct mdc_array *, uint32_t, uint64_t,
		    uint64_t, uint32_t *, uint64_t *);
enum mdc_error	mdc_rebuild(const struct mdc_geom *, uint64_t,
		    uint8_t *const *, const uint8_t *, size_t);

/* md_update.c */
enum mdc_event {
	MDC_EV_DIRTY,		/* before a write to a clean array */
	MDC_EV_CLEAN,		/* every write has completed */
	MDC_EV_FAIL,		/* argument: member */
	MDC_EV_RESYNC		/* argument: all below is in sync */
};

enum mdc_error	mdc_update_begin(struct mdc_array *, enum mdc_event, uint64_t,
		    uint64_t);
int		mdc_update_fill(struct mdc_array *, uint32_t, uint64_t *,
		    uint32_t *);
enum mdc_error	mdc_update_failed(struct mdc_array *, uint32_t);
int		mdc_update_done(struct mdc_array *);
void		mdc_ask(struct mdc_array *, enum mdc_event, uint64_t);
enum mdc_work	mdc_work(struct mdc_array *, uint64_t);
void		mdc_work_failed(struct mdc_array *, uint32_t);
int		mdc_unflushed(struct mdc_array *);
int		mdc_settled(const struct mdc_array *);

/* md_raid5.c */
enum mdc_r5kind {
	MDC_R5_READ,
	MDC_R5_WRITE,
	MDC_R5_RESYNC
};

enum mdc_r5todo {
	MDC_R5_NOTHING,
	MDC_R5_GET,
	MDC_R5_PUT
};

/* What mdc_raid5_step() wants. */
enum mdc_r5next {
	MDC_R5_IO,		/* do what the roles have in todo */
	MDC_R5_FAIL,		/* the member with role bad has failed */
	MDC_R5_DONE
};

/* Where a write takes the new parity from. */
enum mdc_r5how {
	MDC_R5_DATAONLY,	/* there is no parity */
	MDC_R5_CHANGE,		/* old parity, old and new data */
	MDC_R5_COMPUTE		/* all data */
};

struct mdc_r5role {
	uint8_t		*buf;		/* from the caller */
	uint8_t		*user;		/* NULL if not part of the request */
	enum mdc_r5todo	todo;
	uint8_t		failed;		/* set by the caller */
	uint8_t		repaired;	/* rewritten after a read error */
};

/* The same sectors on every member of a row.  The caller provides roles. */
struct mdc_r5op {
	struct mdc_r5role *roles;
	uint64_t	msec;		/* member data sector */
	uint32_t	len;
	uint32_t	bad;		/* role, see MDC_R5_FAIL */
	enum mdc_error	error;		/* the result */
	uint8_t		corrected;	/* a resync has found a difference */
	uint8_t		unfit;		/* the parity is as wrong as before */
	enum mdc_r5kind	kind;		/* set by the core, not to be changed */
	/* Private to the core. */
	struct mdc_r5op	*next;
	uint64_t	first;		/* of all that it covers */
	uint32_t	all;		/* len, as it was set up */
	enum mdc_r5how	how;
	uint8_t		tried;		/* ways that need too much */
	uint8_t		again;		/* a place that was left out */
	unsigned	phase;
	uint32_t	parity;		/* role */
	uint32_t	missing;	/* in the array, at the last step */
	uint8_t		running;
	uint8_t		failing;
	uint8_t		nofix;		/* the array must not be written */
};

/* What is left of a request. */
struct mdc_r5req {
	enum mdc_r5kind	kind;
	uint64_t	sector;
	uint64_t	len;
	uint8_t		*data;
	uint32_t	col;		/* in the current row */
};

/* What has come of an operation, see mdc_raid5_leave(). */
enum mdc_r5left {
	MDC_R5_GOON,
	MDC_R5_HOLE,		/* a resync has left these sectors out */
	MDC_R5_WAIT		/* a resync cannot go on, try later */
};

struct mdc_r5queue {
	struct mdc_r5op	*first;
};

enum mdc_error	mdc_raid5_request(const struct mdc_array *, struct mdc_r5req *,
		    enum mdc_r5kind, uint64_t, uint64_t, uint8_t *);
int		mdc_raid5_cut(const struct mdc_array *, struct mdc_r5req *,
		    uint32_t, struct mdc_r5op *);
int		mdc_raid5_resync(struct mdc_array *, uint32_t,
		    struct mdc_r5op *);
uint64_t	mdc_resync_reached(const struct mdc_array *);
enum mdc_r5next	mdc_raid5_step(const struct mdc_array *, struct mdc_r5op *);
void		mdc_raid5_enter(struct mdc_r5queue *, struct mdc_r5op *);
struct mdc_r5op	*mdc_raid5_next(struct mdc_r5queue *);
enum mdc_r5left	mdc_raid5_leave(struct mdc_array *, struct mdc_r5queue *,
		    struct mdc_r5op *);

/* md_raid1.c */
void		mdc_raid1_setup(const struct mdc_array *, struct mdc_r5op *,
		    enum mdc_r5kind, uint64_t, uint32_t, uint8_t *);
int		mdc_raid1_resync(struct mdc_array *, uint32_t,
		    struct mdc_r5op *);
enum mdc_r5next	mdc_raid1_step(const struct mdc_array *, struct mdc_r5op *);
enum mdc_error	mdc_copy_map(const struct mdc_array *, uint64_t, uint32_t,
		    uint32_t, uint32_t *, uint64_t *);

/* md_raid6.c */
enum mdc_error	mdc_raid6_setup(const struct mdc_array *, struct mdc_r5op *,
		    uint64_t, uint32_t, uint8_t *);
enum mdc_r5next	mdc_raid6_step(const struct mdc_array *, struct mdc_r5op *,
		    uint8_t **, uint8_t *);

#endif /* !_MDCORE_H_ */
