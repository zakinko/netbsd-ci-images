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

#ifndef _T_LIB_H_
#define	_T_LIB_H_

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/mdcore_impl.h"

#define	T_MAXDEV	10

#ifndef nitems
#define	nitems(x)	(sizeof(x) / sizeof((x)[0]))
#endif

extern unsigned t_checks, t_failures;

#define	CHECK(c, ...) do {						\
	t_checks++;							\
	if (!(c)) {							\
		t_failures++;						\
		printf("%s:%d: %s: ", __FILE__, __LINE__, #c);		\
		printf(__VA_ARGS__);					\
		printf("\n");						\
	}								\
} while (0)

int	t_result(const char *);
void	*t_alloc(size_t, size_t);
size_t	t_load(const char *, uint8_t *, size_t);
unsigned t_split(char *, char **, unsigned);
void	t_fix(uint8_t *, enum mdc_version);
uint32_t t_rand(void);
void	t_seed(uint64_t);
void	t_feed(const uint8_t *, size_t);

/* What to put in a made-up set of members. */
struct t_spec {
	enum mdc_version version;
	int32_t		level;
	uint32_t	layout, chunk, n, ndev;
	uint64_t	devsize, size, data_offset, data_size;
	uint32_t	features;
	uint64_t	events, resync;
	int		bitmap;
};

struct t_kit {
	struct t_spec	spec;
	unsigned	nm;
	uint8_t		raw[T_MAXDEV][MDC_SBSIZE];
	uint8_t		bitmap[T_MAXDEV][MDC_BMSBSIZE];
	uint8_t		badlog[T_MAXDEV][MDC_BBSIZE];
	struct mdc_member m[T_MAXDEV];
	struct mdc_role	roles[MDC_MAXDEV];
	struct mdc_array a;
};

void	t_build(struct t_kit *, const struct t_spec *);
void	t_decode(struct t_kit *);
enum mdc_error t_assemble(struct t_kit *);

#endif /* !_T_LIB_H_ */
