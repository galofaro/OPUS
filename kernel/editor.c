#include "editor.h"
#include "keyboard.h"

/**
 * row_end() - Find the next visual break without changing any bytes
 *
 * @doc:   Document
 * @start: First byte in the row
 * @width: Available cells, at least one
 *
 * Return: Exclusive end offset.
 */
static unsigned row_end(const struct editor_document *doc, unsigned start,
                        unsigned width)
{
    unsigned space = start;
    unsigned i = start;
    while (i < doc->length && doc->text[i] != '\n' && i - start < width)
    {
        if (doc->text[i++] == ' ')
        {
            space = i;
        }
    }
    if (i < doc->length && doc->text[i] > ' ' && space > start)
    {
        return space;
    }
    return i;
}

/**
 * editor_layout() - Index visual rows and locate the insertion point
 *
 * @doc:  Document with a valid cursor
 * @view: Output rows and current row, with width already set
 */
void editor_layout(const struct editor_document *doc, struct editor_view *view)
{
    unsigned start = 0;
    view->count = 0;
    for (;;)
    {
        unsigned end = row_end(doc, start, view->width);
        if (start <= doc->cursor)
        {
            view->current = view->count;
        }
        view->rows[view->count++] = (struct editor_row){start, end};
        if (end - start == view->width)
        {
            start = end;
            continue;
        }
        if (end == doc->length)
        {
            return;
        }
        start = end + (doc->text[end] == '\n');
    }
}

/**
 * vertical() - Keep the preferred visual column through shorter rows
 *
 * @doc:    Active document
 * @view:   Current layout
 * @target: Destination row, possibly outside the document
 */
static void vertical(struct editor_document *doc, struct editor_view *view,
                     unsigned target)
{
    if (target >= view->count)
    {
        return;
    }
    struct editor_row row = view->rows[target];
    unsigned last = row.end;
    if (target + 1 < view->count && view->rows[target + 1].start == last)
    {
        --last;
    }
    unsigned pos = row.start + doc->preferred_column;
    doc->cursor = pos < last ? pos : last;
    view->current = target;
}

/**
 * horizontal() - Move one gap or find a logical line boundary
 *
 * @doc: Active document
 * @key: Horizontal navigation key
 */
static void horizontal(struct editor_document *doc, unsigned key)
{
    if (key == KEY_LEFT || key == KEY_HOME)
    {
        while (doc->cursor && (key == KEY_LEFT ||
               doc->text[doc->cursor - 1] != '\n'))
        {
            --doc->cursor;
            if (key == KEY_LEFT)
            {
                break;
            }
        }
        return;
    }
    while (doc->cursor < doc->length &&
           (key == KEY_RIGHT || doc->text[doc->cursor] != '\n'))
    {
        ++doc->cursor;
        if (key == KEY_RIGHT)
        {
            break;
        }
    }
}

/**
 * editor_key() - Apply one navigation or editing key atomically
 *
 * @doc:  Active document
 * @view: Layout matching the document
 * @key:  ASCII or keyboard_key value
 *
 * Return: Empty string or a notification.
 */
const char *editor_key(struct editor_document *doc, struct editor_view *view,
                       unsigned key)
{
    if (key == KEY_UP || key == KEY_DOWN)
    {
        vertical(doc, view, key == KEY_UP ? view->current - 1 :
                                           view->current + 1);
        return "";
    }
    if (key == KEY_LEFT || key == KEY_RIGHT ||
        key == KEY_HOME || key == KEY_END)
    {
        horizontal(doc, key);
    }
    else if (key == KEY_DELETE || key == '\b')
    {
        if (key == '\b' ? !doc->cursor : doc->cursor == doc->length)
        {
            return "";
        }
        doc->cursor -= key == '\b';
        --doc->length;
        for (unsigned i = doc->cursor; i < doc->length; ++i)
        {
            doc->text[i] = doc->text[i + 1];
        }
        doc->modified = true;
    }
    else
    {
        if (key != '\t' && key != '\n' && (key < 32 || key > 126))
        {
            return "";
        }
        unsigned n = key == '\t' ? 4 : 1;
        if (n > EDITOR_CAPACITY - doc->length)
        {
            return "BUFFER FULL";
        }
        for (unsigned i = doc->length; i > doc->cursor; --i)
        {
            doc->text[i + n - 1] = doc->text[i - 1];
        }
        for (unsigned i = 0; i < n; ++i)
        {
            doc->text[doc->cursor++] = key == '\t' ? ' ' : key;
        }
        doc->length += n;
        doc->modified = true;
    }
    editor_layout(doc, view);
    doc->preferred_column = doc->cursor - view->rows[view->current].start;
    return "";
}
