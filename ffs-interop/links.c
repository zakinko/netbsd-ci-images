/* links <file> <dir> <n>: <dir>/l0 .. に <file> への link を n 個。links -d <dir> <n>: 空の directory を n 個。 */
#include <sys/stat.h>
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int
main(int argc, char **argv)
{
	char b[1024];
	int i, n = atoi(argv[3]), d = strcmp(argv[1], "-d") == 0;

	for (i = 0; i < n; i++) {
		snprintf(b, sizeof(b), "%s/l%d", argv[2], i);
		if (d ? mkdir(b, 0755) : link(argv[1], b))
			err(1, "%s", b);
	}
	return 0;
}
