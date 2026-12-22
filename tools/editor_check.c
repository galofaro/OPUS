#include "editor.h"
#include "keyboard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct editor_document doc;
static struct editor_view view;

/**
 * reset() - Load a test string with the cursor at the beginning
 *
 * @text:  Initial contents
 * @width: Visual row width
 */
static void reset(const char *text, unsigned width)
{
    memset(&doc, 0, sizeof doc);
    doc.length = strlen(text);
    memcpy(doc.text, text, doc.length);
    view.width = width;
    editor_layout(&doc, &view);
}

/**
 * press() - Apply a key and verify cursor bounds
 *
 * @key: Input code
 *
 * Return: Notification text.
 */
static const char *press(unsigned key)
{
    const char *result = editor_key(&doc, &view, key);
    assert(doc.cursor <= doc.length && doc.length <= EDITOR_CAPACITY);
    assert(view.current < view.count);
    struct editor_row row = view.rows[view.current];
    assert(row.start <= doc.cursor && doc.cursor <= row.end);
    assert(doc.cursor - row.start < view.width);
    return result;
}

/**
 * check_navigation() - Exercise preferred columns and logical boundaries
 */
static void check_navigation(void)
{
    reset("ABCDE\nX\n\n12345", 6);
    press(KEY_UP);
    press('\b');
    assert(!doc.modified && !doc.cursor);
    press(KEY_END);
    press(KEY_DOWN);
    assert(doc.cursor == 7);
    press(KEY_DOWN);
    assert(doc.cursor == 8);
    press(KEY_DOWN);
    assert(doc.cursor == 14);
    press(KEY_DOWN);
    press(KEY_DELETE);
    assert(!doc.modified && doc.cursor == 14);

    reset("one two three", 6);
    assert(view.count == 3 && view.rows[1].start == 4);
    press(KEY_RIGHT);
    press(KEY_DOWN);
    press(KEY_DOWN);
    assert(doc.cursor == 9);
    press(KEY_HOME);
    assert(!doc.cursor);
    press(KEY_END);
    assert(doc.cursor == doc.length && !doc.modified);

    reset("abcdefgh", 4);
    press(KEY_END);
    assert(view.current == 2 && doc.cursor == 8);
    press(KEY_UP);
    assert(doc.cursor == 4);
    press('\n');
    press(KEY_LEFT);
    press(KEY_DELETE);
    assert(doc.length == 8 && !memcmp(doc.text, "abcdefgh", 8));
}

/**
 * check_capacity() - Test full insertions, rejected tabs and empty rows
 */
static void check_capacity(void)
{
    reset("", 80);
    for (unsigned i = 0; i < 1023; ++i)
    {
        press('\t');
    }
    press('A');
    press(KEY_HOME);
    assert(!strcmp(press('\t'), "BUFFER FULL"));
    assert(!doc.cursor && doc.length == 4093 && doc.text[4092] == 'A');
    press(KEY_DELETE);
    press('\t');
    assert(doc.length == 4096 && doc.text[4095] == 'A');
    press(KEY_END);
    assert(!strcmp(press('B'), "BUFFER FULL"));
    assert(doc.cursor == 4096);
    press('\b');
    press('C');
    assert(doc.text[4095] == 'C' && doc.cursor == 4096);

    reset("", 1);
    for (unsigned i = 0; i < EDITOR_CAPACITY; ++i)
    {
        press('\n');
    }
    assert(view.count == 4097 && view.current == 4096);
}

/**
 * main() - Check editor operations without a framebuffer
 *
 * Return: Zero on success.
 */
int main(void)
{
    check_navigation();
    check_capacity();
    puts("VIGIL navigation, wrapping and capacity passed");
    return 0;
}
