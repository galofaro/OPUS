#ifndef OPUS_EDITOR_H
#define OPUS_EDITOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum
{
    EDITOR_CAPACITY = 4096
};

struct editor_document
{
    uint8_t text[EDITOR_CAPACITY];
    size_t length;
    size_t cursor;
    size_t preferred_column;
    bool modified;
};

/* A visual row excludes the LF. Soft wraps share a gap with the next row. */
struct editor_row
{
    uint16_t start;
    uint16_t end;
};

struct editor_view
{
    struct editor_row rows[EDITOR_CAPACITY + 1];
    unsigned count;
    unsigned current;
    unsigned width;
};

void editor_layout(const struct editor_document *doc, struct editor_view *view);
const char *editor_key(struct editor_document *doc, struct editor_view *view,
                       unsigned key);
const char *editor_run(const char *name);

#endif
