/*
 * illumos: write and read an ACE ACL with acl(2), the everyone@ ACE
 * carrying a raw access mask.  ace_t masks use the NFSv4 wire values.
 *
 *   om_ace set path mask     owner@ full, everyone@ BASE|mask
 *   om_ace get path
 */
#include <sys/types.h>
#include <sys/acl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define	BASE	0x00120081u	/* READ_DATA|READ_ATTRIBUTES|READ_ACL|SYNCHRONIZE */
#define	FULL	0x001f01ffu

int
main(int argc, char **argv)
{
	ace_t a[64];
	int i, n;
	uint32_t mask;

	if (argc < 3)
		return (2);
	if (strcmp(argv[1], "get") == 0) {
		n = acl(argv[2], ACE_GETACL, 64, a);
		if (n < 0) {
			printf("get %s: errno %d (%s)\n", argv[2], errno,
			    strerror(errno));
			return (1);
		}
		for (i = 0; i < n; i++)
			printf("get %s: ace %d type %u flags 0x%04x "
			    "mask 0x%08x who %d\n", argv[2], i, a[i].a_type,
			    a[i].a_flags, a[i].a_access_mask, (int)a[i].a_who);
		return (0);
	}
	if (argc < 4)
		return (2);
	mask = BASE | strtoul(argv[3], NULL, 0);
	memset(a, 0, sizeof (a));
	a[0].a_who = (uid_t)-1;
	a[0].a_flags = ACE_OWNER;
	a[0].a_type = ACE_ACCESS_ALLOWED_ACE_TYPE;
	a[0].a_access_mask = FULL;
	a[1].a_who = (uid_t)-1;
	a[1].a_flags = ACE_EVERYONE;
	a[1].a_type = ACE_ACCESS_ALLOWED_ACE_TYPE;
	a[1].a_access_mask = mask;
	i = acl(argv[2], ACE_SETACL, 2, a);
	printf("set %s mask 0x%08x: %s errno %d (%s)\n", argv[2], mask,
	    i == 0 ? "ok" : "FAIL", i == 0 ? 0 : errno,
	    i == 0 ? "-" : strerror(errno));
	return (i != 0);
}
