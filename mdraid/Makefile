# Works with BSD make and GNU make.
#
#	make			build/mdinspect
#	make test		everything there is to test
#	make fuzz		libFuzzer, needs clang; does not end by itself
#	make fuzz5		the same for t_raid5
#
# CC and CFLAGS can be set; EMU runs the programs, for instance
#	make test CC="s390x-linux-gnu-gcc -static" EMU=qemu-s390x
#	make test SANITIZE="-fsanitize=address,undefined \
#	    -fno-sanitize-recover=all"

CC=		cc
CFLAGS=		-O2 -g
WARN=		-std=c99 -Wall -Wextra -Wconversion -Wsign-conversion \
		-Wshadow -Wstrict-prototypes -Wmissing-prototypes \
		-Wcast-qual -Wpointer-arith -Werror
FEATURES=	-D_GNU_SOURCE
EMU=
SANITIZE=
STEPS=		400000
FUZZ=		300000
STORIES=	300
CRASHES=	20000

B=		build
V=		tests/vectors
# The programs leave their memory to exit(3); the core allocates none.
RUN=		ASAN_OPTIONS=detect_leaks=0 $(EMU)
C=		$(CC) $(CFLAGS) $(WARN) $(FEATURES) $(SANITIZE)
HDRS=		src/mdcore.h src/mdcore_impl.h
CORE=		src/md_super.c src/md_bitmap.c src/md_layout.c \
		src/md_array.c src/md_stripe.c src/md_update.c \
		src/md_raid1.c src/md_raid5.c src/md_raid6.c
FILES=		tools/member.c tools/member.h
TLIB=		tests/t_lib.c
THDRS=		$(HDRS) tests/t_lib.h
TESTS=		$(B)/t_unit $(B)/t_vectors $(B)/t_assembly $(B)/t_update \
		$(B)/t_cut $(B)/t_rules $(B)/t_raid5 $(B)/fuzz_alone $(B)/pattern

all: $(B)/mdinspect

$(B)/mdinspect: tools/mdinspect.c $(FILES) $(CORE) $(HDRS)
	@mkdir -p $(B)
	$(C) -Isrc -o $@ tools/mdinspect.c tools/member.c $(CORE)

$(B)/t_unit: tests/t_unit.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_unit.c $(TLIB) $(CORE)

$(B)/t_vectors: tests/t_vectors.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_vectors.c $(TLIB) $(CORE)

$(B)/t_assembly: tests/t_assembly.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_assembly.c $(TLIB) $(CORE)

$(B)/t_update: tests/t_update.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_update.c $(TLIB) $(CORE)

$(B)/t_cut: tests/t_cut.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_cut.c $(TLIB) $(CORE)

$(B)/t_rules: tests/t_rules.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_rules.c $(TLIB) $(CORE)

$(B)/t_raid5: tests/t_raid5.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/t_raid5.c $(TLIB) $(CORE)

$(B)/fuzz_alone: tests/fuzz.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -DSTANDALONE -o $@ tests/fuzz.c $(TLIB) $(CORE)

$(B)/pattern: tests/pattern.c
	@mkdir -p $(B)
	$(C) -o $@ tests/pattern.c

# Not part of the tests: what tests/linux.py uses.
$(B)/mdwrite: tests/mdwrite.c $(FILES) $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -Isrc -o $@ tests/mdwrite.c tools/member.c $(TLIB) $(CORE)

# For freebsd/tests/hostile.sh.
$(B)/hostile: tests/hostile.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/hostile.c $(TLIB) $(CORE)

# For freebsd/tests/pair.sh.
$(B)/pair: tests/pair.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -o $@ tests/pair.c $(TLIB) $(CORE)

$(B)/images.done:
	@mkdir -p $(B)/images
	for f in $(V)/images/*/m*.img.xz; do \
		d=$${f%/*}; m=$${f##*/}; \
		xz -dc $$f >$(B)/images/$${d##*/}.$${m%.img.xz} || exit 1; \
	done
	touch $@

test: $(B)/mdinspect $(TESTS) $(B)/images.done
	$(RUN) $(B)/t_unit
	$(RUN) $(B)/t_vectors $(V) $(B)/images
	$(RUN) $(B)/t_assembly $(V)/assembly.tsv
	$(RUN) $(B)/t_update $(V) $(STEPS)
	$(RUN) $(B)/t_cut $(V)
	$(RUN) $(B)/t_rules
	$(RUN) $(B)/t_raid5 $(STORIES) $(CRASHES)
	$(RUN) $(B)/t_raid5 $(STORIES) $(CRASHES) 1
	$(RUN) $(B)/fuzz_alone $(FUZZ) $(V)/superblocks/*/m?.sb.bin
	ASAN_OPTIONS=detect_leaks=0 sh tests/tool.sh "$(EMU) $(B)/mdinspect" \
	    "$(EMU) $(B)/pattern" $(V) $(B)/images

$(B)/fuzz: tests/fuzz.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -fsanitize=fuzzer,address,undefined -o $@ tests/fuzz.c \
	    $(TLIB) $(CORE)

fuzz: $(B)/fuzz $(B)/fuzz_alone
	mkdir -p $(B)/corpus
	$(B)/fuzz_alone -s $(B)/corpus 300 $(V)/superblocks/*/m?.sb.bin
	$(B)/fuzz -max_len=17900 $(FUZZFLAGS) $(B)/corpus

$(B)/fuzz_raid5: tests/t_raid5.c $(TLIB) $(CORE) $(THDRS)
	@mkdir -p $(B)
	$(C) -DLIBFUZZER -fsanitize=fuzzer,address,undefined -o $@ \
	    tests/t_raid5.c $(TLIB) $(CORE)

fuzz5: $(B)/fuzz_raid5
	mkdir -p $(B)/corpus5
	$(B)/fuzz_raid5 -max_len=65536 $(FUZZFLAGS) $(B)/corpus5

clean:
	rm -rf $(B)

.PHONY: all test fuzz fuzz5 clean
