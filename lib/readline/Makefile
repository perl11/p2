include ../../config.inc
# installed as lib/potion/readline: libpotion/libp2 are one directory up (as RPATH_SUB in ../../Makefile)
ifeq (${WIN32}${APPLE}${CYGWIN},000)
RPATH = -Wl,-z,origin -Wl,-rpath,'$$ORIGIN/..'
else
RPATH =
endif
SRC   = linenoise.c
ifeq ($(WIN32),1)
  SRC  += win32fixes.c
  LIBS += -lws2_32
endif

ifeq ($(WIN32),1)
  OBJEXT = obj
else
  OBJEXT = o
endif

all: readline${LOADEXT}

readline${LOADEXT}: linenoise.c linenoise.h
static: readline.${OBJEXT} linenoise.${OBJEXT}

%.${OBJEXT}: %.c
	@$(CC) -c $(CFLAGS) -o $@ $(INCS) $<

%${LOADEXT}: %.c
	@if [ -f ../../libp2.a ]; then mv ../../libp2.a ../../libp2.a.tmp; fi
	@$(CC) $(CFLAGS) -o $@ $(INCS) $(LDDLLFLAGS) ${RPATH} $(SRC) $< ${LIBPTH} -lp2 $(LIBS)
	@if [ -f ../../libp2.a.tmp ]; then mv ../../libp2.a.tmp ../../libp2.a; fi

test:

clean:
	@rm -f readline${LOADEXT} *.o *.obj
