include ../test_defines.mk

TARGET = run_test
SOURCES += $(wildcard ./*.c)
OBJECTS = $(addprefix $(OBJDIR)/,$(notdir $(SOURCES:.c=.o)))

# WRAP_FUNC and MOCK_WRAP already defined in test_defines.mk
# Make sure to use += to not overwrite MOCK_WRAP
MOCK_WRAP += netmodel_getFirstParameter \
			ares_query \
			ares_getaddrinfo \
			ares_parse_ns_reply

include ../test_targets.mk
