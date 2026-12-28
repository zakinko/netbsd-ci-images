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
 * The members: finding their superblocks, and the thread that each has for
 * what cannot be done without sleeping, writing the superblock and flushing the
 * cache of the disk.  mdc_work() says when that has to be done.
 */

#include <sys/param.h>
#include <sys/disk.h>
#include <sys/dkio.h>
#include <sys/fcntl.h>
#include <sys/ioctl.h>
#include <sys/kauth.h>
#include <sys/kmem.h>
#include <sys/kthread.h>
#include <sys/systm.h>
#include <sys/vnode.h>

#include "mdraid.h"

/* ---- Superblocks. ---- */

/* One transfer from or to a member, whole sectors; waits for it. */
static int
mdraid_transfer(struct vnode *vp, struct buf *bp, u_int flags, uint64_t sector,
    void *data, size_t size)
{
	int error;

	buf_init(bp);
	bp->b_cflags = BC_BUSY;
	bp->b_flags = (int)flags;
	bp->b_data = data;
	bp->b_bufsize = bp->b_bcount = bp->b_resid = (int)size;
	bp->b_blkno = bp->b_rawblkno = (daddr_t)sector;
	error = VOP_STRATEGY(vp, bp);
	if (error == 0)
		error = biowait(bp);
	if (error == 0 && bp->b_resid != 0)
		error = EIO;
	buf_destroy(bp);
	return error;
}

/* Read at least size bytes.  The result is *sizep long. */
static uint8_t *
mdraid_read(struct mdraid_member *mb, uint64_t devsize, u_int secsize,
    uint64_t sector, size_t size, size_t *sizep)
{
	uint8_t *data;

	size = roundup2(size, secsize);
	/* The position may come from a damaged superblock. */
	if (size == 0 || size > MAXPHYS || sector >= devsize ||
	    size / MDC_SECTOR > devsize - sector ||
	    sector % (secsize / MDC_SECTOR) != 0)
		return NULL;
	data = kmem_alloc(size, KM_SLEEP);
	if (mdraid_transfer(mb->mb_vp, &mb->mb_buf, B_READ, sector, data,
	    size) != 0) {
		kmem_free(data, size);
		return NULL;
	}
	*sizep = size;
	return data;
}

/* Find the superblock, and read what it points to. */
int
mdraid_probe(struct mdraid_member *mb, struct mdc_member *m, uint64_t devsize,
    u_int secsize)
{
	enum mdc_version v;
	struct mdc_sb sb;
	uint64_t sector;
	uint8_t *raw;
	size_t size;

	/* A superblock has to be a whole number of sectors. */
	if (secsize < MDC_SECTOR || secsize > MDC_SBSIZE || !powerof2(secsize))
		return ENXIO;
	m->devsize = devsize;
	for (v = 0; v < MDC_NVERSIONS; v++) {
		if (mdc_sb_position(v, devsize, &sector) != MDC_OK)
			continue;
		raw = mdraid_read(mb, devsize, secsize, sector, MDC_SBSIZE,
		    &size);
		if (raw == NULL)
			continue;
		if (mdc_sb_decode(raw, v, devsize, secsize,
		    MDC_ORDER_LE | MDC_ORDER_BE, &sb) != MDC_OK ||
		    (m->raw != NULL && !mdc_sb_newer(&sb, &m->sb))) {
			kmem_free(raw, size);
			continue;
		}
		if (m->raw != NULL)
			kmem_free(m->raw, mb->mb_rawsize);
		m->raw = raw;
		m->sb = sb;
		mb->mb_rawsize = size;
	}
	if (m->raw == NULL)
		return ENOENT;
	m->why = MDC_OK;
	/* If these cannot be read, mdc_assemble() draws the conclusions. */
	if ((m->sb.features & MDC_F_BITMAP) != 0 && m->sb.bitmap_off != 0)
		m->bitmap = mdraid_read(mb, devsize, secsize, m->sb.sector +
		    (uint64_t)(int64_t)m->sb.bitmap_off, MDC_BMSBSIZE,
		    &mb->mb_bitmapsize);
	if ((m->sb.features & MDC_F_BADBLOCKS) != 0)
		m->badlog = mdraid_read(mb, devsize, secsize, m->sb.sector +
		    (uint64_t)(int64_t)m->sb.bb_off,
		    (size_t)m->sb.bb_secs * MDC_SECTOR, &mb->mb_badlogsize);
	return 0;
}

void
mdraid_forget(struct mdraid_member *mb, struct mdc_member *m)
{

	if (m->raw != NULL)
		kmem_free(m->raw, mb->mb_rawsize);
	if (m->bitmap != NULL)
		kmem_free(__UNCONST(m->bitmap), mb->mb_bitmapsize);
	if (m->badlog != NULL)
		kmem_free(__UNCONST(m->badlog), mb->mb_badlogsize);
	memset(m, 0, sizeof(*m));
}

/* ---- The threads of the members. ---- */

/*
 * What has been written becomes durable.  A device that does not know the
 * question has no cache that it could lose.
 */
static int
mdraid_cachesync(struct vnode *vp)
{
	int force = 1;
	int error;

	error = VOP_IOCTL(vp, DIOCCACHESYNC, &force, FREAD | FWRITE,
	    kauth_cred_get());
	return error == ENOTTY || error == EPASSTHROUGH || error == ENODEV ||
	    error == EOPNOTSUPP ? 0 : error;
}

static int
mdraid_do(struct mdraid_member *mb, enum mdraid_job job)
{
	struct mdraid_softc *sc = mb->mb_sc;
	const struct mdc_member *m = &sc->sc_mdc[mb - sc->sc_members];
	int error = 0;

	/* m->raw stays as it is until this round is over. */
	if (job == MDRAID_J_WRITE)
		error = mdraid_transfer(mb->mb_vp, &mb->mb_buf, B_WRITE,
		    mb->mb_sector, m->raw, (size_t)mb->mb_nsect * MDC_SECTOR);
	if (error == 0)
		error = mdraid_cachesync(mb->mb_vp);
	return error;
}

static void
mdraid_member_thread(void *arg)
{
	struct mdraid_member *mb = arg;
	struct mdraid_softc *sc = mb->mb_sc;
	enum mdraid_job job;
	int error;

	mutex_enter(&sc->sc_lock);
	for (;;) {
		while ((job = mb->mb_job) == MDRAID_J_NONE)
			cv_wait(&mb->mb_cv, &sc->sc_lock);
		if (job == MDRAID_J_EXIT)
			break;
		mutex_exit(&sc->sc_lock);
		error = mdraid_do(mb, job);
		mutex_enter(&sc->sc_lock);
		mb->mb_error = error;
		mb->mb_job = MDRAID_J_NONE;
		if (--sc->sc_jobs == 0)
			mdraid_kick(sc);
	}
	mutex_exit(&sc->sc_lock);
	kthread_exit(0);
}

static void
mdraid_give(struct mdraid_member *mb, enum mdraid_job job)
{
	struct mdraid_softc *sc = mb->mb_sc;

	mutex_enter(&sc->sc_lock);
	KASSERT(mb->mb_job == MDRAID_J_NONE);
	mb->mb_job = job;
	if (job != MDRAID_J_EXIT)
		sc->sc_jobs++;
	cv_signal(&mb->mb_cv);
	mutex_exit(&sc->sc_lock);
}

int
mdraid_member_start(struct mdraid_member *mb)
{

	return kthread_create(PRI_BIO, KTHREAD_MPSAFE | KTHREAD_MUSTJOIN, NULL,
	    mdraid_member_thread, mb, &mb->mb_lwp, "mdraidm%td",
	    mb - mb->mb_sc->sc_members);
}

void
mdraid_member_stop(struct mdraid_member *mb)
{

	if (mb->mb_lwp == NULL)
		return;
	mdraid_give(mb, MDRAID_J_EXIT);
	kthread_join(mb->mb_lwp);
	mb->mb_lwp = NULL;
}

/* ---- For the worker: updates and flushes. ---- */

/* A member has failed; mdc_work() decides what that means. */
void
mdraid_fail(struct mdraid_softc *sc, uint32_t i, const char *what)
{

	if (!sc->sc_members[i].mb_lost)
		printf("mdraid %s: %s: %s\n", sc->sc_name,
		    sc->sc_members[i].mb_name, what);
	sc->sc_members[i].mb_lost = true;
	mdc_ask(&sc->sc_array, MDC_EV_FAIL, i);
}

/* Every member in use flushes its cache.  Returns how many do. */
static u_int
mdraid_flush_all(struct mdraid_softc *sc)
{
	u_int i, n = 0;

	for (i = 0; i < sc->sc_nmembers; i++) {
		sc->sc_members[i].mb_error = 0;
		if (sc->sc_mdc[i].state != MDC_M_ACTIVE)
			continue;
		mdraid_give(&sc->sc_members[i], MDRAID_J_FLUSH);
		n++;
	}
	return n;
}

static u_int
mdraid_write_all(struct mdraid_softc *sc)
{
	struct mdraid_member *mb;
	u_int i, n = 0;

	for (i = 0; i < sc->sc_nmembers; i++) {
		mb = &sc->sc_members[i];
		mb->mb_error = 0;
		if (!mdc_update_fill(&sc->sc_array, i, &mb->mb_sector,
		    &mb->mb_nsect))
			continue;
		mdraid_give(mb, MDRAID_J_WRITE);
		n++;
	}
	return n;
}

/* All members have done their job. */
static void
mdraid_collect(struct mdraid_softc *sc)
{
	const enum mdraid_owner owner = sc->sc_owner;
	u_int i;

	sc->sc_owner = MDRAID_O_NONE;
	for (i = 0; i < sc->sc_nmembers; i++) {
		if (sc->sc_members[i].mb_error == 0)
			continue;
		sc->sc_members[i].mb_error = 0;
		if (owner == MDRAID_O_USER) {
			sc->sc_noflush |= 1U << i;
			mdraid_fail(sc, i, "cannot flush its cache");
		} else {
			printf("mdraid %s: %s: superblock or cache not "
			    "written\n", sc->sc_name,
			    sc->sc_members[i].mb_name);
			mdc_work_failed(&sc->sc_array, i);
		}
	}
}

/*
 * A flush succeeds if those that could not do it are not in use any more, and
 * the disks say so: what they have lost is on the others.
 */
static void
mdraid_flushed(struct mdraid_softc *sc)
{
	struct mdraid_flush *fl;
	int error = 0;
	u_int i;

	sc->sc_settling = false;
	for (i = 0; i < sc->sc_nmembers; i++)
		if ((sc->sc_noflush & 1U << i) != 0 &&
		    sc->sc_mdc[i].state == MDC_M_ACTIVE)
			error = EIO;
	if (sc->sc_noflush != 0 && !mdc_writable(&sc->sc_array))
		error = EIO;
	/* Or the core has found out before. */
	if (mdc_unflushed(&sc->sc_array))
		error = EIO;
	if (error != 0)
		sc->sc_unflushed = true;
	sc->sc_noflush = 0;
	mutex_enter(&sc->sc_lock);
	while ((fl = SIMPLEQ_FIRST(&sc->sc_flushing)) != NULL) {
		SIMPLEQ_REMOVE_HEAD(&sc->sc_flushing, fl_link);
		fl->fl_error = error;
		fl->fl_done = true;
	}
	cv_broadcast(&sc->sc_flushcv);
	mutex_exit(&sc->sc_lock);
}

/* Does somebody wait in mdraid_flush()? */
static bool
mdraid_flush_start(struct mdraid_softc *sc)
{
	bool wanted;

	mutex_enter(&sc->sc_lock);
	/* Those that come later may have written later. */
	SIMPLEQ_CONCAT(&sc->sc_flushing, &sc->sc_flushes);
	wanted = !SIMPLEQ_EMPTY(&sc->sc_flushing);
	mutex_exit(&sc->sc_lock);
	if (!wanted)
		return false;
	sc->sc_settling = true;
	if (sc->sc_unflushed) {
		sc->sc_unflushed = false;
		if (mdraid_flush_all(sc) != 0)
			sc->sc_owner = MDRAID_O_USER;
	}
	return true;
}

/* Go on with superblocks and flushes.  Returns whether anything has changed. */
bool
mdraid_meta(struct mdraid_softc *sc)
{
	struct mdc_array *a = &sc->sc_array;
	enum mdc_work work;
	bool busy;

	mutex_enter(&sc->sc_lock);
	busy = sc->sc_jobs != 0;
	mutex_exit(&sc->sc_lock);
	if (busy)
		return false;
	if (sc->sc_owner != MDRAID_O_NONE)
		mdraid_collect(sc);
	else if (mdc_settled(a) && !sc->sc_settling)
		return mdraid_flush_start(sc);

	work = mdc_work(a, (uint64_t)time_second);
	if (work != MDC_W_NOTHING) {
		sc->sc_owner = MDRAID_O_CORE;
		return (work == MDC_W_FLUSH ? mdraid_flush_all(sc) :
		    mdraid_write_all(sc)) == 0;
	}
	if (sc->sc_settling)
		mdraid_flushed(sc);
	return true;
}

/* What has been written before becomes durable.  Sleeps. */
int
mdraid_flush(struct mdraid_softc *sc)
{
	struct mdraid_flush fl = { .fl_done = false };

	mutex_enter(&sc->sc_lock);
	SIMPLEQ_INSERT_TAIL(&sc->sc_flushes, &fl, fl_link);
	mdraid_kick(sc);
	while (!fl.fl_done)
		cv_wait(&sc->sc_flushcv, &sc->sc_lock);
	mutex_exit(&sc->sc_lock);
	return fl.fl_error;
}
