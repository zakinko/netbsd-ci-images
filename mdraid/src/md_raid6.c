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
 * Reading RAID4 and RAID6 with members missing or sectors that cannot be read:
 * the specification 6.5, 6.6.  These are not written to, so there is no lock.
 */

#include "mdcore_impl.h"

/*
 * Set up a read of len sectors that lie within one chunk.  The caller does the
 * same as for md_raid5.c, but for the queue.
 */
enum mdc_error
mdc_raid6_setup(const struct mdc_array *a, struct mdc_r5op *op,
    uint64_t sector, uint32_t len, uint8_t *data)
{
	enum mdc_error e;
	uint64_t row, msec, n;
	uint32_t r, role;

	e = mdc_row_map(a, sector, len, &role, &row, &msec, &n);
	if (e != MDC_OK)
		return e;
	if (n < len)
		return MDC_E_RANGE;
	/* Above this the parity may be wrong, 3.5. */
	if (msec + len > a->resync)
		return MDC_E_UNREADABLE;
	op->kind = MDC_R5_READ;
	op->msec = msec;
	op->len = len;
	op->phase = 0;
	op->error = MDC_OK;
	for (r = 0; r < a->geom.n; r++) {
		op->roles[r].user = r == role ? data : NULL;
		op->roles[r].failed = 0;
		op->roles[r].todo = MDC_R5_GET;
	}
	return MDC_OK;
}

/* bufs and have give mdc_rebuild() an entry for each role. */
enum mdc_r5next
mdc_raid6_step(const struct mdc_array *a, struct mdc_r5op *op, uint8_t **bufs,
    uint8_t *have)
{
	const size_t size = (size_t)op->len * MDC_SECTOR;
	uint32_t r, want = 0;

	if (op->phase++ == 0)
		return MDC_R5_IO;
	for (r = 0; r < a->geom.n; r++) {
		bufs[r] = op->roles[r].buf;
		have[r] = !op->roles[r].failed;
		if (op->roles[r].user != NULL)
			want = r;
	}
	/* What the others lack does not matter if this one has the data. */
	if (!have[want])
		op->error = mdc_rebuild(&a->geom, op->msec / a->geom.chunk,
		    bufs, have, size);
	if (op->error == MDC_OK)
		memcpy(op->roles[want].user, bufs[want], size);
	return MDC_R5_DONE;
}
