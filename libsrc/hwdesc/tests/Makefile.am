noinst_PROGRAMS = scheddecode nodectest hwprint hwdebug ninfo tpolicy
scheddecode_SOURCES = scheddecode.c
nodectest_SOURCES = nodectest.c
hwprint_SOURCES = hwprint.c
hwdebug_SOURCES = hwdebug.c
ninfo_SOURCES = ninfo.c
tpolicy_SOURCES = tpolicy.c
AM_CPPFLAGS = -I../../../include
LDADD = ../../../libbenv.la
hwdebug_CPPFLAGS = -I..
tpolicy_CPPFLAGS = -I..


testbuilds: scheddecode nodectest hwprint ninfo

# Tests do not contribute to the documentation, so only an empty target
# is included here
mandoc:
htmldoc:
