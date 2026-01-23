noinst_LTLIBRARIES = libbenvtopomet.la
libbenvtopomet_la_SOURCES = topometrics.c
DIST_SUBDIRS =

testbuilds:

#	(cd tests && $(MAKE) testbuilds)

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
