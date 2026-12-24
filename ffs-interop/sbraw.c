/*
 * どの OS でも: sbraw <image> [nohash]: superblock の欄を offset で読む (little endian)。
 * nohash は check hash の無い、2018 年より前の FreeBSD が作った形にする。
 * offset は NetBSD の sys/ufs/ffs/fs.h から offsetof で出した。
 */
#include <err.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static unsigned char b[8192];
static uint32_t g32(int o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint64_t g64(int o) { uint64_t v; memcpy(&v, b + o, 8); return v; }

int
main(int argc, char **argv)
{
	static const int loc[] = { 65536, 8192 };
	int fd, i;

	if ((fd = open(argv[1], argc > 2 ? O_RDWR : O_RDONLY)) < 0)
		err(1, "%s", argv[1]);
	for (i = 0; i < 2; i++) {
		if (pread(fd, b, sizeof(b), loc[i]) != sizeof(b))
			err(1, "read");
		if (g32(1372) == 0x19540119 || g32(1372) == 0x19012038 ||
		    (g32(1372) == 0x011954 && loc[i] == 8192))
			break;
	}
	if (i == 2)
		errx(1, "no superblock");
	if (argc > 2) {
		uint32_t f = g32(1312) & ~0x200, z = 0;
		memcpy(b + 1312, &f, 4); memcpy(b + 1308, &z, 4); memcpy(b + 1304, &z, 4);
		if (pwrite(fd, b, sizeof(b), loc[i]) != sizeof(b))
			err(1, "write");
	}
	printf("magic %x clean %d old_flags %#x flags %#x qbmask %#jx fsbtodb %d jver %d jloc %ju,%ju,%ju,%ju "
	    "jold %d jclean %d jtime %jd time %d/%d ndir %d/%jd nbfree %d/%jd\n", g32(1372), b[209], b[211], g32(1312), (uintmax_t)g64(1336),
	    g32(100), b[864], (uintmax_t)g64(872), (uintmax_t)g64(880), (uintmax_t)g64(888), (uintmax_t)g64(896),
	    (int)g32(1288), (int)g32(1292), (intmax_t)g64(1296), (int)g32(32), (int)g64(1072), g32(192), (intmax_t)g64(1008), g32(196), (intmax_t)g64(1016));
	return 0;
}
