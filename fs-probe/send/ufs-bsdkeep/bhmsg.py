# fs/buffer.c: tell who writes or cleans the buffers of the blocks 1464 to 1471
import re, sys
s = open(sys.argv[1]).read()
s = s.replace('#include "internal.h"\n', '''#include "internal.h"

static noinline bool bh_msg(struct buffer_head *bh, int line, const char *what)
{
	if (bh->b_size == 2048 && bh->b_blocknr >= 1464 && bh->b_blocknr < 1472)
		printk("BHM %d %s block %llu state %lx folio %lx %s ptr %llx %ps %ps %ps\\n", line, what,
		       (unsigned long long)bh->b_blocknr, bh->b_state, bh->b_folio->index,
		       bh->b_folio->mapping && S_ISBLK(bh->b_folio->mapping->host->i_mode) ? "bdev" : "file",
		       *(unsigned long long *)bh->b_data, __builtin_return_address(0), (void *)_RET_IP_, current->comm);
	return true;
}
''', 1)
assert 'bh_msg' in s
s = re.sub(r'(?<!test_)\bclear_buffer_dirty\(bh\);', '({ if (buffer_dirty(bh)) bh_msg(bh, __LINE__, "clean"); clear_buffer_dirty(bh); });', s)
s = re.sub(r'\btest_clear_buffer_dirty\(bh\)', '(bh_msg(bh, __LINE__, "take") && test_clear_buffer_dirty(bh))', s)
s = re.sub(r'(\tif \(!)test_set_buffer_dirty\(bh\)', r'\1test_set_buffer_dirty(bh) && bh_msg(bh, __LINE__, "dirty")', s)
s = s.replace('%ps %ps %ps\\n', '%pS %pS %s\\n')
m = re.search(r'\nstatic void __bh_submit\([^{]*\{\n(?:\t[^\n]*;\n)*', s) or re.search(r'\n[a-z ]*__bh_submit\([^;{]*\{\n(?:\t[^\n]*;\n)*', s)
s = s[:m.end()] + '\n\tbh_msg(bh, (__force int)opf, "submit");\n' + s[m.end():]
open(sys.argv[1], 'w').write(s)
