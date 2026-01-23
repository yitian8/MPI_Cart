AM_CPPFLAGS = -I../../include
noinst_LTLIBRARIES = libbenvhwdesc.la
libbenvhwdesc_la_SOURCES = hwdescutil.c nodeinfo.c hwdescimpl.h

DIST_SUBDIRS = tests

# See src/hwinfo for a sample program
testbuilds:
	(cd tests && $(MAKE) testbuilds)
clean-local:
	(cd tests && $(MAKE) clean)

# Extensions to the automake Makefile to support use of doctext to
# create documentation
include $(abs_top_srcdir)/Makefile.doc
# Documentation targets
mandoc: $(mandoc_path3) $(SOURCES)
	$(DOCTEXT) $(DOCTEXT_MAN_OPTIONS) -mpath $(mandoc_path3) -ext 3 \
		$(SOURCES)
htmldoc: $(htmldoc_path3) $(SOURCES)
	$(DOCTEXT) $(DOCTEXT_HTML_OPTIONS) -mpath $(htmldoc_path3) \
		$(SOURCES)

