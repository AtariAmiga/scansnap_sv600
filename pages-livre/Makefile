ifeq ($(origin BOOK),undefined)
BOOK := .
BUILD := build
CFLAGS ?= -O2 -Wall -Wextra
.DEFAULT_GOAL := all

.PHONY: all
all: $(BUILD)/sv600-split-book $(BUILD)/sv600-finish-page $(BUILD)/sv600-straighten-text

$(BUILD):
	mkdir -p $@
endif

BOOK_SPLIT := $(BOOK)/book-page-split/book-page-split.c $(BOOK)/book-page-split/book-page-split.h
BOOK_DEWARP := $(BOOK)/book-page-dewarp/book-page-dewarp.c $(BOOK)/book-page-dewarp/book-page-dewarp.h
PPM_IMAGE := $(BOOK)/ppm-image/ppm-image.c $(BOOK)/ppm-image/ppm-image.h
BOOK_FINISH := $(BOOK)/book-page-finish/book-page-finish.c $(BOOK)/book-page-finish/book-page-finish.h
BOOK_BORDER := $(BOOK)/book-page-clean-border/book-page-clean-border.c $(BOOK)/book-page-clean-border/book-page-clean-border.h
BOOK_BACKGROUND := $(BOOK)/book-page-clean-background/book-page-clean-background.c $(BOOK)/book-page-clean-background/book-page-clean-background.h
BOOK_TEXT := $(BOOK)/book-text-dewarp/book-text-dewarp.c $(BOOK)/book-text-dewarp/book-text-dewarp.h
BOOK_HEADER := $(BOOK)/book-header-dewarp/book-header-dewarp.c $(BOOK)/book-header-dewarp/book-header-dewarp.h

$(BUILD)/sv600-split-book: $(BOOK)/command-line/split-book.c $(BOOK_SPLIT) $(BOOK_DEWARP) $(PPM_IMAGE) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book: $(BOOK)/book-page-split/book-page-split__test.c $(BOOK_SPLIT) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-book-dewarp: $(BOOK)/book-page-dewarp/book-page-dewarp__test.c $(BOOK_DEWARP) $(BOOK)/book-page-split/book-page-split.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

.PHONY: test-pages
test-pages: $(BUILD)/test-book $(BUILD)/test-book-dewarp $(BUILD)/test-book-finish $(BUILD)/test-book-clean-border $(BUILD)/test-book-clean-background $(BUILD)/test-book-text-dewarp $(BUILD)/test-book-header-dewarp
	$(BUILD)/test-book
	$(BUILD)/test-book-dewarp
	$(BUILD)/test-book-finish
	$(BUILD)/test-book-clean-border
	$(BUILD)/test-book-clean-background
	$(BUILD)/test-book-text-dewarp
	$(BUILD)/test-book-header-dewarp

$(BUILD)/sv600-finish-page: $(BOOK)/command-line/finish-page.c $(BOOK_FINISH) $(BOOK_BORDER) $(BOOK_BACKGROUND) $(PPM_IMAGE) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book-finish: $(BOOK)/book-page-finish/book-page-finish__test.c $(BOOK_FINISH) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book-clean-border: $(BOOK)/book-page-clean-border/book-page-clean-border__test.c $(BOOK_BORDER) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-book-clean-background: $(BOOK)/book-page-clean-background/book-page-clean-background__test.c $(BOOK_BACKGROUND) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/sv600-straighten-text: $(BOOK)/command-line/straighten-text.c $(BOOK_TEXT) $(BOOK_HEADER) $(PPM_IMAGE) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book-text-dewarp: $(BOOK)/book-text-dewarp/book-text-dewarp__test.c $(BOOK_TEXT) $(BOOK_HEADER) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book-header-dewarp: $(BOOK)/book-header-dewarp/book-header-dewarp__test.c $(BOOK_HEADER) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(BOOK) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm
