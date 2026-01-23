AM_CPPFLAGS = -I../../include
noinst_LTLIBRARIES = libbenvta.la
libbenvta_la_SOURCES = tarray.c gplot.c
DIST_SUBDIRS =

testbuilds:
#	(cd tests && $(MAKE) testbuilds)
clean-local:
#	(cd tests && $(MAKE) clean)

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
