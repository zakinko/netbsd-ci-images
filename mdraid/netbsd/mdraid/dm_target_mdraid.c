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
 * The interface to dm:
 *
 *	0 <sectors> mdraid <uuid> <ro|rw|rw-degraded> <device> ...
 *
 * The table only says where to look.  What the array is, and whether it may be
 * written, is read from the superblocks and decided by src/.
 */

#include <sys/param.h>
#include <sys/kmem.h>
#include <sys/module.h>
#include <sys/systm.h>
#include <sys/vnode.h>

#include "dm.h"
#include "mdraid.h"

#define	MDRAID_ARGS	2	/* before the devices */

MODULE(MODULE_CLASS_MISC, dm_target_mdraid, "dm");

/* Digits in groups, as mdadm prints them, or with dashes. */
static int
mdraid_uuid(const char *s, uint8_t *uuid)
{
	unsigned i, digit;

	for (i = 0; *s != '\0'; s++) {
		if (*s == ':' || *s == '-')
			continue;
		if (*s >= '0' && *s <= '9')
			digit = (unsigned)(*s - '0');
		else if (*s >= 'a' && *s <= 'f')
			digit = (unsigned)(*s - 'a') + 10;
		else if (*s >= 'A' && *s <= 'F')
			digit = (unsigned)(*s - 'A') + 10;
		else
			return EINVAL;
		if (i == 32)
			return EINVAL;
		if (i % 2 == 0)
			uuid[i / 2] = (uint8_t)(digit << 4);
		else
			uuid[i / 2] |= (uint8_t)digit;
		i++;
	}
	return i == 32 ? 0 : EINVAL;
}

static void
mdraid_free(struct mdraid_softc *sc)
{
	struct mdraid_member *mb;
	u_int i;

	mdraid_stop(sc);
	for (i = 0; i < sc->sc_nmembers; i++) {
		mb = &sc->sc_members[i];
		mdraid_member_stop(mb);
		mdraid_forget(mb, &sc->sc_mdc[i]);
		cv_destroy(&mb->mb_cv);
		if (mb->mb_pdev != NULL)
			dm_pdev_decr(mb->mb_pdev);
	}
	mdraid_io_detach(sc);
	cv_destroy(&sc->sc_flushcv);
	cv_destroy(&sc->sc_cv);
	mutex_destroy(&sc->sc_lock);
	kmem_free(sc, sizeof(*sc));
}

static struct mdraid_softc *
mdraid_alloc(const char *name)
{
	struct mdraid_softc *sc;

	sc = kmem_zalloc(sizeof(*sc), KM_SLEEP);
	mutex_init(&sc->sc_lock, MUTEX_DEFAULT, IPL_BIO);
	cv_init(&sc->sc_cv, "mdraid");
	cv_init(&sc->sc_flushcv, "mdsync");
	TAILQ_INIT(&sc->sc_reads);
	TAILQ_INIT(&sc->sc_writes);
	SIMPLEQ_INIT(&sc->sc_done);
	SIMPLEQ_INIT(&sc->sc_flushes);
	SIMPLEQ_INIT(&sc->sc_flushing);
	SLIST_INIT(&sc->sc_freereqs);
	SIMPLEQ_INIT(&sc->sc_freepieces);
	SIMPLEQ_INIT(&sc->sc_cutting);
	SIMPLEQ_INIT(&sc->sc_freeops);
	SIMPLEQ_INIT(&sc->sc_parked);
	strlcpy(sc->sc_name, name, sizeof(sc->sc_name));
	return sc;
}

/*
 * Open a member and look at it.  One that is not of this array is an error, for
 * the table is wrong then.
 */
static int
mdraid_add(struct mdraid_softc *sc, dm_table_entry_t *table_en,
    const char *name, const uint8_t *uuid)
{
	const u_int i = sc->sc_nmembers++;
	struct mdraid_member *mb = &sc->sc_members[i];
	struct mdc_member *m = &sc->sc_mdc[i];
	dm_pdev_t *pdev;
	int error;

	mb->mb_sc = sc;
	cv_init(&mb->mb_cv, "mdraidm");
	mb->mb_name = name;
	/* dm would cut it off. */
	if (strlen(name) >= sizeof(pdev->name))
		return ENAMETOOLONG;
	pdev = mb->mb_pdev = dm_pdev_insert(name);
	if (pdev == NULL)
		return ENXIO;
	mb->mb_name = pdev->name;
	mb->mb_vp = pdev->pdev_vnode;
	/* dm shares it between tables, but nobody else may write to it. */
	if (pdev->ref_cnt != 1)
		return EBUSY;
	dm_table_add_deps(table_en, pdev);
	if (pdev->pdev_secsize < DEV_BSIZE ||
	    pdev->pdev_numsec > MDC_MAXSECTORS / (pdev->pdev_secsize /
	    DEV_BSIZE))
		return ENXIO;
	error = mdraid_probe(mb, m, pdev->pdev_numsec * (pdev->pdev_secsize /
	    DEV_BSIZE), pdev->pdev_secsize);
	if (error != 0)
		return error;
	if (memcmp(m->sb.uuid, uuid, sizeof(m->sb.uuid)) != 0)
		return EINVAL;
	if (sc->sc_secsize < pdev->pdev_secsize / DEV_BSIZE)
		sc->sc_secsize = pdev->pdev_secsize / DEV_BSIZE;
	return 0;
}

/* May the array be written, and has the user asked for that? */
static int
mdraid_mode(struct mdraid_softc *sc, const char *mode)
{
	struct mdc_array *a = &sc->sc_array;

	if (strcmp(mode, "rw-degraded") == 0)
		mdc_allow_degraded(a);
	else if (strcmp(mode, "ro") == 0)
		mdc_read_only(a);
	else if (strcmp(mode, "rw") != 0)
		return EINVAL;
	/* This says why, before the next question hides it. */
	if (a->writev != MDC_OK && a->writev != MDC_E_READONLY)
		printf("mdraid %s: read-only: %s\n", sc->sc_name,
		    mdc_strerror(a->writev));
	else if (a->geom.level == 4 || a->geom.level == 6 ||
	    a->geom.level == 10) {
		if (a->writev == MDC_OK)
			printf("mdraid %s: read-only: RAID%d is not written "
			    "to\n", sc->sc_name, a->geom.level);
		mdc_read_only(a);
	}
	return 0;
}

static int
mdraid_assemble(struct mdraid_softc *sc, const dm_table_entry_t *table_en,
    const char *mode)
{
	struct mdc_array *a = &sc->sc_array;
	u_int i;
	int error;

	if (mdc_assemble(a, sc->sc_mdc, sc->sc_nmembers, sc->sc_roles,
	    MDRAID_MAXDEV) != MDC_OK) {
		printf("mdraid %s: not started: %s\n", sc->sc_name,
		    mdc_strerror(a->readv));
		return EINVAL;
	}
	for (i = 0; i < sc->sc_nmembers; i++)
		if (sc->sc_mdc[i].state != MDC_M_ACTIVE)
			printf("mdraid %s: %s is not used: %s\n", sc->sc_name,
			    sc->sc_members[i].mb_name,
			    sc->sc_mdc[i].state != MDC_M_REFUSED ?
			    "not in sync" :
			    mdc_strerror(sc->sc_mdc[i].refused));
	if (sc->sc_secsize < a->lbs / DEV_BSIZE)
		sc->sc_secsize = a->lbs / DEV_BSIZE;
	/* A last sector that is not whole cannot be used. */
	if (table_en->length != rounddown2(a->geom.sectors,
	    (uint64_t)sc->sc_secsize)) {
		printf("mdraid %s: the array has %" PRIu64 " sectors\n",
		    sc->sc_name, a->geom.sectors);
		return EINVAL;
	}
	if ((error = mdraid_mode(sc, mode)) != 0)
		return error;
	return 0;
}

static int
mdraid_threads(struct mdraid_softc *sc)
{
	u_int i;
	int error;

	for (i = 0; i < sc->sc_nmembers; i++)
		if ((error = mdraid_member_start(&sc->sc_members[i])) != 0)
			return error;
	return mdraid_start(sc);
}

static int
dm_target_mdraid_init(dm_table_entry_t *table_en, int argc, char **argv)
{
	struct mdraid_softc *sc;
	uint8_t uuid[16];
	size_t len;
	int i, error;

	if (argc <= MDRAID_ARGS || argc > MDRAID_ARGS + MDRAID_MAXDEV)
		return EINVAL;
	/* dm_target_mdraid_table() gives this back. */
	for (len = 0, i = 0; i < argc; i++)
		len += strlen(argv[i]) + 1;
	if (len > DM_MAX_PARAMS_SIZE || strlen(argv[0]) >= sizeof(sc->sc_name))
		return E2BIG;
	if ((error = mdraid_uuid(argv[0], uuid)) != 0)
		return error;

	sc = mdraid_alloc(argv[0]);
	sc->sc_secsize = 1;
	for (i = MDRAID_ARGS; i < argc; i++)
		if ((error = mdraid_add(sc, table_en, argv[i], uuid)) != 0) {
			printf("mdraid %s: %s: error %d\n", sc->sc_name,
			    argv[i], error);
			goto fail;
		}
	strlcpy(sc->sc_mode, argv[1], sizeof(sc->sc_mode));
	if ((error = mdraid_assemble(sc, table_en, argv[1])) != 0)
		goto fail;
	mdraid_io_attach(sc);
	if ((error = mdraid_threads(sc)) != 0)
		goto fail;
	table_en->target_config = sc;
	return 0;
fail:
	mdraid_free(sc);
	return error;
}

/* Also called when the table could not be loaded. */
static int
dm_target_mdraid_destroy(dm_table_entry_t *table_en)
{

	if (table_en->target_config != NULL)
		mdraid_free(table_en->target_config);
	dm_target_unbusy(table_en->target);
	return 0;
}

static int
dm_target_mdraid_strategy(dm_table_entry_t *table_en, struct buf *bp)
{

	mdraid_strategy(table_en->target_config, bp);
	return 0;
}

static int
dm_target_mdraid_sync(dm_table_entry_t *table_en)
{

	return mdraid_flush(table_en->target_config);
}

static int
dm_target_mdraid_secsize(dm_table_entry_t *table_en, unsigned int *secsizep)
{
	const struct mdraid_softc *sc = table_en->target_config;

	*secsizep = sc == NULL ? 0 : sc->sc_secsize * DEV_BSIZE;
	return 0;
}

static char *
dm_target_mdraid_info(void *target_config)
{
	struct mdraid_softc *sc = target_config;
	char *params;

	/* dm shows the entry before dm_target_mdraid_init() has finished. */
	if (sc == NULL)
		return NULL;
	params = kmem_zalloc(DM_MAX_PARAMS_SIZE, KM_SLEEP);
	mutex_enter(&sc->sc_lock);
	strlcpy(params, sc->sc_status, DM_MAX_PARAMS_SIZE);
	mutex_exit(&sc->sc_lock);
	return params;
}

static char *
dm_target_mdraid_table(void *target_config)
{
	const struct mdraid_softc *sc = target_config;
	char *params;
	u_int i;

	if (sc == NULL)
		return NULL;
	params = kmem_zalloc(DM_MAX_PARAMS_SIZE, KM_SLEEP);
	snprintf(params, DM_MAX_PARAMS_SIZE, "%s %s", sc->sc_name,
	    sc->sc_mode);
	for (i = 0; i < sc->sc_nmembers; i++) {
		strlcat(params, " ", DM_MAX_PARAMS_SIZE);
		strlcat(params, sc->sc_members[i].mb_name, DM_MAX_PARAMS_SIZE);
	}
	return params;
}

static int
mdraid_attach(void)
{
	dm_target_t *dmt;

	if ((dmt = dm_target_lookup("mdraid")) != NULL) {
		dm_target_unbusy(dmt);
		return EEXIST;
	}
	dmt = dm_target_alloc("mdraid");
	dmt->version[0] = 1;
	dmt->init = dm_target_mdraid_init;
	dmt->destroy = dm_target_mdraid_destroy;
	dmt->strategy = dm_target_mdraid_strategy;
	dmt->sync = dm_target_mdraid_sync;
	dmt->secsize = dm_target_mdraid_secsize;
	dmt->info = dm_target_mdraid_info;
	dmt->table = dm_target_mdraid_table;
	dmt->max_argc = MDRAID_ARGS + MDRAID_MAXDEV + 1;
	return dm_target_insert(dmt);
}

static int
dm_target_mdraid_modcmd(modcmd_t cmd, void *arg)
{

	switch (cmd) {
	case MODULE_CMD_INIT:
		return mdraid_attach();
	case MODULE_CMD_FINI:
		return dm_target_rem("mdraid");
	default:
		return ENOTTY;
	}
}
