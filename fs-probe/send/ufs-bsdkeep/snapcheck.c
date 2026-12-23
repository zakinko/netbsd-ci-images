/*
 * Look at the snapshots in images of UFS1 and UFS2, of either byte order and
 * any size, without mounting them:
 *
 *	snapcheck count <img>		di_blocks against the blocks that are there,
 *					and whether the cylinder groups have them in use
 *	snapcheck cmp <before> <after>	what each snapshot shows, block by block
 *	snapcheck meta <img>		"sector count" of the inode and indirect
 *					blocks of the snapshots, for faults
 *	snapcheck free <img>		the same of what is free
 *
 * An empty pointer means the block in its place, 1 and 2 one that was not in
 * use.  The indirect blocks of a snapshot are in its own view too and change
 * with every copy; FreeBSD does not copy those either (ffs_copyonwrite(),
 * "everything of our own").  Offsets are those of ufs/ffs/fs.h and
 * ufs/ufs/dinode.h.
 */
#define _FILE_OFFSET_BITS 64
#include <endian.h>
#include <err.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FSMAXSNAP	20
#define NDADDR		12
#define NIADDR		3

struct list { uint64_t *v; size_t n, max; };
struct img {
	const char *name;
	int fd, swap, u2;
	uint32_t sblkno, cblkno, iblkno, dblkno, cgoff, cgmask, ncg, bsize, fsize, frag, ipg, fpg, cgsize, isize;
	uint64_t size, blocks;		/* in fragments, and in blocks */
	int nsnap;
	uint32_t snap[FSMAXSNAP];
};
struct view {			/* of one snapshot, with the last indirect blocks read */
	struct img *im;
	uint64_t ptr[NDADDR + NIADDR], dblocks, at[NIADDR];
	unsigned char *buf[NIADDR];
	struct list own;
};

static uint32_t g32(struct img *im, const void *p) { uint32_t v; memcpy(&v, p, 4); return im->swap ? __builtin_bswap32(v) : v; }
static uint64_t g64(struct img *im, const void *p) { uint64_t v; memcpy(&v, p, 8); return im->swap ? __builtin_bswap64(v) : v; }
static uint64_t gptr(struct img *im, const void *p, unsigned i) { return im->u2 ? g64(im, (char *)p + 8 * i) : g32(im, (char *)p + 4 * i); }

static void add(struct list *l, uint64_t v)
{
	if (l->n == l->max && !(l->v = realloc(l->v, (l->max = l->max * 2 + 64) * sizeof(*l->v))))
		err(1, "realloc");
	l->v[l->n++] = v;
}
static int cmp64(const void *a, const void *b) { uint64_t x = *(uint64_t *)a, y = *(uint64_t *)b; return x < y ? -1 : x > y; }
static void rd(struct img *im, uint64_t frag, void *p, size_t len)
{
	ssize_t n = pread(im->fd, p, len, frag * im->fsize);

	if (n < 0) err(1, "%s: fragment %" PRIu64, im->name, frag);
	memset((char *)p + n, 0, len - n);
}
static uint64_t cgbase(struct img *im, uint32_t g) { return (uint64_t)g * im->fpg + (im->u2 ? 0 : (uint64_t)im->cgoff * (g & ~im->cgmask)); }
static uint32_t inopb(struct img *im) { return im->bsize / im->isize; }
static uint64_t inoblk(struct img *im, uint32_t i) { return cgbase(im, i / im->ipg) + im->iblkno + (uint64_t)(i % im->ipg / inopb(im)) * im->frag; }

static void img_open(struct img *im, const char *name)
{
	static const off_t where[] = { 65536, 8192 };
	unsigned char s[8192];
	unsigned int i, k;

	memset(im, 0, sizeof(*im)); im->name = name;
	if ((im->fd = open(name, O_RDONLY)) < 0) err(1, "%s", name);
	for (i = 0; i < 4; i++) {
		im->swap = i & 1;
		if (pread(im->fd, s, sizeof(s), where[i / 2]) != sizeof(s)) err(1, "%s", name);
		im->u2 = g32(im, s + 1372) == 0x19540119;
		if (im->u2 || g32(im, s + 1372) == 0x011954) break;
	}
	if (i == 4) errx(1, "%s: no superblock", name);
	im->sblkno = g32(im, s + 8); im->cblkno = g32(im, s + 12); im->iblkno = g32(im, s + 16); im->dblkno = g32(im, s + 20);
	im->cgoff = g32(im, s + 24); im->cgmask = g32(im, s + 28); im->ncg = g32(im, s + 44);
	im->bsize = g32(im, s + 48); im->fsize = g32(im, s + 52); im->frag = g32(im, s + 56);
	im->cgsize = g32(im, s + 160); im->ipg = g32(im, s + 184); im->fpg = g32(im, s + 188);
	im->isize = im->u2 ? 256 : 128;
	im->size = im->u2 ? g64(im, s + 1080) : g32(im, s + 36);
	im->blocks = (im->size + im->frag - 1) / im->frag;
	for (k = 0; k < FSMAXSNAP && (im->snap[k] = g32(im, s + 1116 + 4 * k)); k++) im->nsnap++;
}

static void own_rec(struct view *v, uint64_t blk, int lv)
{
	struct img *im = v->im;
	unsigned char *b;
	unsigned i;

	add(&v->own, blk);
	if (!lv) return;
	if (!(b = malloc(im->bsize))) err(1, "malloc");
	rd(im, blk, b, im->bsize);
	for (i = 0; i < im->bsize / (im->u2 ? 8 : 4); i++)
		if (gptr(im, b, i) > 2) own_rec(v, gptr(im, b, i), lv - 1);
	free(b);
}
static void view_open(struct view *v, struct img *im, uint32_t ino)
{
	unsigned char *b = malloc(im->bsize), *d;
	int i;

	memset(v, 0, sizeof(*v)); v->im = im;
	rd(im, inoblk(im, ino), b, im->bsize);
	d = b + ino % im->ipg % inopb(im) * im->isize;
	for (i = 0; i < NDADDR + NIADDR; i++) v->ptr[i] = gptr(im, d + (im->u2 ? 112 : 40), i);
	v->dblocks = im->u2 ? g64(im, d + 24) : g32(im, d + 104);
	free(b);
	for (i = 0; i < NIADDR; i++) {
		if (!(v->buf[i] = malloc(im->bsize))) err(1, "malloc");
		if (v->ptr[NDADDR + i]) own_rec(v, v->ptr[NDADDR + i], i);
	}
	qsort(v->own.v, v->own.n, sizeof(uint64_t), cmp64);
}
static uint64_t view_ptr(struct view *v, uint64_t l)
{
	struct img *im = v->im;
	uint64_t n = im->bsize / (im->u2 ? 8 : 4), span = n, p;
	int lv, i;

	if (l < NDADDR) return v->ptr[l];
	for (l -= NDADDR, lv = 0; l >= span; lv++) { if (lv == NIADDR - 1) return 0; l -= span; span *= n; }
	p = v->ptr[NDADDR + lv];
	for (i = lv; i >= 0; i--) {
		if (p <= 2) return p;
		if (v->at[i] != p) { rd(im, p, v->buf[i], im->bsize); v->at[i] = p; }
		span /= n; p = gptr(im, v->buf[i], l / span); l %= span;
	}
	return p;
}

/* The free fragments of cylinder group @g, as in the file: a set bit is free. */
static unsigned char *cgfree(struct img *im, uint32_t g, unsigned char *b)
{
	rd(im, cgbase(im, g) + im->cblkno, b, im->bsize);
	if (g32(im, b + 4) != 0x090255) errx(1, "cylinder group %u: bad magic", g);
	return b + g32(im, b + 96);
}

static void do_count(struct img *im)
{
	unsigned char *b = malloc(im->bsize), *fr = NULL;
	uint32_t have = -1;
	int i;

	for (i = 0; i < im->nsnap; i++) {
		struct view v; struct list l = { 0 };
		uint64_t n, p, last = 0, isfree = 0, twice = 0, cnt;
		size_t k;

		view_open(&v, im, im->snap[i]);
		for (k = 0; k < v.own.n; k++) add(&l, v.own.v[k]);
		for (n = 0; n < im->blocks || n < NDADDR; n++) if ((p = view_ptr(&v, n)) > 2) add(&l, p);
		/* the list after the last block */
		for (; n < im->blocks + 4096; n++) if ((p = view_ptr(&v, n)) > 2) add(&l, p); else if (!p) break;
		qsort(l.v, l.n, sizeof(uint64_t), cmp64);
		for (k = 0; k < l.n; k++) {
			uint32_t g = l.v[k] / im->fpg, r = l.v[k] % im->fpg;

			if (l.v[k] == last) twice++;
			last = l.v[k];
			if (g != have) fr = cgfree(im, have = g, b);
			for (n = 0; n < im->frag; n++) if (fr[(r + n) / 8] >> ((r + n) % 8) & 1) break;
			if (n < im->frag && ++isfree <= 4) printf("R     block at %" PRIu64 " is free in cg %u\n", l.v[k], g);
		}
		cnt = l.n * (im->bsize / 512);
		printf("R   snapshot %u: di_blocks %" PRIu64 ", there are %" PRIu64 "%s; %" PRIu64 " marked free, %" PRIu64 " twice\n",
		    im->snap[i], v.dblocks, cnt, cnt == v.dblocks ? "" : " WRONG", isfree, twice);
		free(l.v);
	}
}

static int do_cmp(struct img *a, struct img *b)
{
	unsigned char *x = malloc(a->bsize), *y = malloc(a->bsize);
	int i, bad = 0;

	if (a->nsnap != b->nsnap || memcmp(a->snap, b->snap, sizeof(a->snap)) || a->blocks != b->blocks) errx(1, "not the same snapshots");
	for (i = 0; i < a->nsnap; i++) {
		struct view va, vb;
		uint64_t l, p, q, differ = 0, taken = 0, mine = 0;

		view_open(&va, a, a->snap[i]); view_open(&vb, b, b->snap[i]);
		for (l = 0; l < a->blocks; l++) {
			uint64_t place = l * a->frag;

			p = view_ptr(&va, l); q = view_ptr(&vb, l);
			taken += p != q;
			if ((p == 1 || p == 2) && (q == 1 || q == 2)) continue;
			if (p == 1 || p == 2) memset(x, 0, a->bsize); else rd(a, p ? p : place, x, a->bsize);
			if (q == 1 || q == 2) memset(y, 0, a->bsize); else rd(b, q ? q : place, y, a->bsize);
			if (!memcmp(x, y, a->bsize)) continue;
			if (bsearch(&place, va.own.v, va.own.n, sizeof(place), cmp64)) { mine++; continue; }
			if (++differ <= 8) printf("R     ino %u block %" PRIu64 " (cg %" PRIu64 " +%" PRIu64 ") pointer %" PRIu64 " -> %" PRIu64 " DIFFERS\n",
			    a->snap[i], l, place / a->fpg, place % a->fpg, p, q);
		}
		printf("R   snapshot %u: %" PRIu64 " blocks, %" PRIu64 " copied or taken since, %" PRIu64 " differ, %" PRIu64 " of its own indirect blocks changed\n",
		    a->snap[i], a->blocks, taken, differ, mine);
		bad |= differ != 0;
	}
	return bad;
}

static void run(uint64_t frag, uint64_t n, struct img *im) { printf("%" PRIu64 " %" PRIu64 "\n", frag * (im->fsize / 512), n * (im->fsize / 512)); }
static void do_meta(struct img *im, int ino)
{
	int i; size_t k;

	for (i = 0; i < im->nsnap; i++) {
		struct view v;

		if (ino) { run(inoblk(im, im->snap[i]), im->frag, im); continue; }
		view_open(&v, im, im->snap[i]);
		for (k = 0; k < v.own.n; k++) run(v.own.v[k], im->frag, im);
	}
}
static void do_free(struct img *im)
{
	unsigned char *b = malloc(im->bsize), *fr;
	uint32_t g, r, s;

	for (g = 0; g < im->ncg; g++) {
		fr = cgfree(im, g, b);
		for (r = 0; r < im->fpg; r = s + 1) {
			for (s = r; s < im->fpg && (fr[s / 8] >> (s % 8) & 1); s++);
			if (s - r >= im->frag) run((uint64_t)g * im->fpg + r, s - r, im);
		}
	}
}

int main(int c, char **v)
{
	static struct img a, b;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (c < 3) errx(1, "usage");
	img_open(&a, v[2]);
	if (!strcmp(v[1], "count")) do_count(&a);
	else if (!strcmp(v[1], "meta") || !strcmp(v[1], "inode")) do_meta(&a, v[1][0] == 'i');
	else if (!strcmp(v[1], "free")) do_free(&a);
	else if (!strcmp(v[1], "cmp") && c == 4) { img_open(&b, v[3]); return do_cmp(&a, &b); }
	else errx(1, "usage");
	return 0;
}
