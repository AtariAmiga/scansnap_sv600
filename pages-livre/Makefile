ifeq ($(origin BOOK),undefined)
BOOK := .
BUILD := build
CFLAGS ?= -O2 -Wall -Wextra
.DEFAULT_GOAL := all

.PHONY: all
all: $(BUILD)/sv600-split-book

$(BUILD):
	mkdir -p $@
endif

BOOK_SPLIT := $(BOOK)/book-page-split/book-page-split.c $(BOOK)/book-page-split/book-page-split.h
BOOK_DEWARP := $(BOOK)/book-page-dewarp/book-page-dewarp.c $(BOOK)/book-page-dewarp/book-page-dewarp.h

$(BUILD)/sv600-split-book: $(BOOK)/command-line/split-book.c $(BOOK_SPLIT) $(BOOK_DEWARP) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book: $(BOOK)/book-page-split/book-page-split__test.c $(BOOK_SPLIT) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-book-dewarp: $(BOOK)/book-page-dewarp/book-page-dewarp__test.c $(BOOK_DEWARP) $(BOOK)/book-page-split/book-page-split.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

.PHONY: test-pages
test-pages: $(BUILD)/test-book $(BUILD)/test-book-dewarp
	$(BUILD)/test-book
	$(BUILD)/test-book-dewarp
