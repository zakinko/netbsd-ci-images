/* SU+J の image の journal を壊す: sujmod <image> <unit> <mode> [seed]
 * op: 知らない型  cnt: 記録の数  blk0: 区切りの長さ 0  ino, blkno: 範囲の外
 * trunc: 負の長さ  stale: fs_mtime を進める  none: 全区切りの時刻を変える
 * snap: snapshot の番号を立てる  rand: journal の中を乱数で 20 か所変える */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *im; static size_t sz; static size_t unit;
static uint32_t crc(const uint8_t *p, size_t n) {
	uint32_t c = ~0U; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0x82f63b78 : c >> 1; } return c;
}
static uint32_t *u32(size_t o) { return (uint32_t *)(im + o); }
static uint64_t *u64(size_t o) { return (uint64_t *)(im + o); }

int main(int c, char **v) {
	FILE *f = fopen(v[1], "r+b"); unit = strtoul(v[2], 0, 0); const char *m = v[3];
	srandom(c > 4 ? atoi(v[4]) : 1);
	fseek(f, 0, SEEK_END); sz = ftell(f); rewind(f); im = malloc(sz); if (fread(im, 1, sz, f) != sz) return 1;
	size_t sb = 0; for (size_t o = 8192; o <= 65536; o += 57344) if (*u32(o + 1372) == 0x19540119 || *u32(o + 1372) == 0x00011954) sb = o;
	if (!sb) { puts("no superblock"); return 1; }
	int64_t mt = (int64_t)*u64(sb + 1208); int sbd = 0; size_t n = 0, seg[100000];
	for (size_t o = 0; o + unit <= sz; o += unit) if ((int64_t)*u64(o + 24) == mt && im[o + 16] | im[o + 17] && *u64(o) >= *u64(o + 8) && *u64(o) < 1 << 30 && n < 100000) seg[n++] = o;
	size_t max = 0; for (size_t i = 0; i < n; i++) if (*u64(seg[i]) > *u64(seg[max])) max = i;
	/* 最後の区切りから見て生きている区切りのうち、その型の記録を探す */
	uint64_t old = n ? *u64(seg[max] + 8) : 0; size_t r = 0; int want = !strcmp(m, "ino") ? 1 : !strcmp(m, "blkno") ? 3 : !strcmp(m, "trunc") ? 6 : 0;
	for (size_t i = 0; i < n && !r; i++) if (*u64(seg[i]) >= old)
		for (int k = 1; k <= *(uint16_t *)(im + seg[i] + 16) && k < (int)(unit / 32); k++) { uint32_t op = *u32(seg[i] + k * 32); if (!want || op == (uint32_t)want || (want == 1 && op == 2) || (want == 3 && op == 4)) { r = seg[i] + k * 32; break; } }
	size_t live = 0; for (size_t i = 0; i < n; i++) live += *u64(seg[i]) >= old;
	printf("%s: %zu segments, %zu live, record at %zu; ", m, n, live, r);
	if (!strcmp(m, "op")) *u32(r) = 99;
	else if (!strcmp(m, "cnt")) *(uint16_t *)(im + seg[max] + 16) = 60000;
	else if (!strcmp(m, "blk0")) for (size_t i = 0; i < n; i++) *(uint16_t *)(im + seg[i] + 18) = 0;
	else if (!strcmp(m, "ino")) *u32(r + 4) = 0x7ffffff0;
	else if (!strcmp(m, "blkno")) *u64(r + 8) = 0x7fffffffffLL;
	else if (!strcmp(m, "trunc")) *u64(r + 8) = (uint64_t)-5;
	else if (!strcmp(m, "stale")) { *u64(sb + 1208) = mt + 1; sbd = 1; }
	else if (!strcmp(m, "none")) for (size_t i = 0; i < n; i++) *u64(seg[i] + 24) = mt - 1;
	else if (!strcmp(m, "snap")) { *u32(sb + 1116) = 9; sbd = 1; }
	else if (!strcmp(m, "rand")) for (int i = 0; i < 20 && n; i++) { size_t s; do s = seg[random() % n]; while (*u64(s) < old); im[s + random() % unit] ^= 1 << random() % 8; }
	if (sbd && *u32(sb + 1312) & 0x200) { *u32(sb + 1304) = 0; *u32(sb + 1304) = crc(im + sb, *u32(sb + 104)); }
	puts(r || !want ? "ok" : "NOT FOUND"); rewind(f); return fwrite(im, 1, sz, f) != sz || fclose(f);
}
