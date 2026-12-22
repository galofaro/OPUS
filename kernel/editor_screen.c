#include "editor.h"
#include "display.h"
#include "keyboard.h"
#include "scrin_document.h"

enum
{
    LEFT = 12,
    TOP = 8,
    STEP = 20
};

static struct editor_document doc;
static struct editor_view view;
static struct scrin_document file;
static unsigned first;
static unsigned height;
static unsigned bottom;
static unsigned previous_rows;
static uint16_t previous_width[EDITOR_CAPACITY + 1];

/**
 * label() - Draw a clipped string in a bar
 *
 * @x:    First cell
 * @y:    Pixel row
 * @text: Terminated label
 *
 * Return: Next cell.
 */
static unsigned label(unsigned x, unsigned y, const char *text)
{
    while (*text && x < view.width)
    {
        display_draw_char(*text++, LEFT + x++ * DISPLAY_CELL_WIDTH, y);
    }
    return x;
}

/**
 * number() - Draw a decimal counter
 *
 * @x:     First cell
 * @value: Unsigned counter
 *
 * Return: Next cell.
 */
static unsigned number(unsigned x, unsigned value)
{
    char digits[11];
    unsigned i = sizeof digits - 1;
    digits[i] = 0;
    do
    {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);
    return label(x, bottom, digits + i);
}

/**
 * clear_bar() - Erase one fixed bar
 *
 * @y: Pixel row
 */
static void clear_bar(unsigned y)
{
    for (unsigned x = 0; x < view.width; ++x)
    {
        display_clear_cell(LEFT + x * DISPLAY_CELL_WIDTH, y);
    }
}

/**
 * bars() - Count logical lines independently of wrapping
 *
 * @message: Current notification
 */
static void bars(const char *message)
{
    unsigned line = 1;
    unsigned start = 0;
    for (unsigned i = 0; i < doc.cursor; ++i)
    {
        if (doc.text[i] == '\n')
        {
            ++line;
            start = i + 1;
        }
    }
    clear_bar(TOP);
    clear_bar(bottom);
    unsigned x = label(0, TOP, doc.modified ? "VIGIL * " : "VIGIL   ");
    label(x, TOP, file.name[0] ? file.name : "UNTITLED");
    x = number(label(0, bottom, "LN "), line);
    x = number(label(x, bottom, "  COL "), doc.cursor - start + 1);
    x = number(label(x, bottom, "  "), doc.length);
    x = label(x, bottom, "/4096  ");
    label(x, bottom, *message ? message : "F2 SAVE  ESC EXIT");
}

/**
 * render() - Scroll just enough to expose the current visual row
 *
 * @message: Bottom bar notification
 */
static void render(const char *message)
{
    if (view.current < first)
    {
        first = view.current;
    }
    if (view.current >= first + height)
    {
        first = view.current + 1 - height;
    }
    for (unsigned i = 0; i < previous_rows; ++i)
    {
        for (unsigned j = 0; j < previous_width[i]; ++j)
        {
            display_clear_cell(LEFT + j * DISPLAY_CELL_WIDTH,
                               TOP + (i + 1) * STEP);
        }
    }
    previous_rows = 0;
    bars(message);
    for (unsigned i = first; i < view.count && i < first + height; ++i)
    {
        struct editor_row row = view.rows[i];
        unsigned y = TOP + (i - first + 1) * STEP;
        for (unsigned j = row.start; j < row.end; ++j)
        {
            unsigned x = LEFT + (j - row.start) * DISPLAY_CELL_WIDTH;
            display_draw_char(doc.text[j], x, y);
        }
        previous_width[previous_rows++] = row.end - row.start;
        if (i == view.current)
        {
            unsigned col = doc.cursor - row.start;
            if (doc.cursor == row.end)
            {
                ++previous_width[previous_rows - 1];
            }
            display_invert_cell(LEFT + col * DISPLAY_CELL_WIDTH, y);
        }
    }
}

#ifdef OPUS_VIGIL_DISK
/**
 * prompt_name() - Collect a complete root name with no silent truncation
 *
 * Return: True on Enter with a nonempty name.
 */
static bool prompt_name(void)
{
    unsigned n = 0;
    bool overflow = false;
    for (;;)
    {
        clear_bar(bottom);
        file.name[n] = 0;
        unsigned x = label(0, bottom, overflow ? "NAME TOO LONG " :
                                                "SAVE AS ");
        unsigned skip = n + x >= view.width ? n + x + 1 - view.width : 0;
        x = label(x, bottom, file.name + skip);
        display_invert_cell(LEFT + x * DISPLAY_CELL_WIDTH, bottom);
        unsigned key = keyboard_read_editor();
        if (overflow && key == '\n')
        {
            continue;
        }
        if (key == KEY_ESCAPE || key == '\n')
        {
            return key == '\n' && n;
        }
        if (key == '\b' && n)
        {
            --n;
            overflow = false;
        }
        if (key >= 32 && key <= 126 && n == sizeof file.name - 1)
        {
            overflow = true;
            continue;
        }
        if (key >= 32 && key <= 126)
        {
            file.name[n++] = key;
        }
    }
}
#endif

/**
 * save() - Keep the live buffer and dirty state on every error
 *
 * Return: Notification for the bottom bar.
 */
static const char *save(void)
{
#ifdef OPUS_VIGIL_DISK
    if (file.warning)
    {
        return file.warning;
    }
    bool unnamed = !file.name[0];
    if (unnamed && !prompt_name())
    {
        file.name[0] = 0;
        return "SAVE CANCELLED";
    }
    file.length = doc.length;
    bars("SAVING");
    const char *error = ahci_document(&file, 1);
    if (error)
    {
        if (unnamed)
        {
            file.name[0] = 0;
        }
        return error;
    }
    doc.modified = false;
    return "SAVED";
#else
    return "NO DOCUMENT DISK";
#endif
}

/**
 * open_file() - Load only text that can be edited without loss
 *
 * @name: Root filename or empty for untitled
 *
 * Return: Zero on success or a shell message.
 */
static const char *open_file(const char *name)
{
    file.name[0] = 0;
    file.warning = 0;
    file.exists = 0;
    file.record_crc = 0;
    file.bytes = doc.text;
    doc.length = 0;
    doc.cursor = 0;
    doc.preferred_column = 0;
    doc.modified = false;
    if (!*name)
    {
        return 0;
    }
#ifdef OPUS_VIGIL_DISK
    unsigned n = 0;
    while (name[n])
    {
        if (n == sizeof file.name - 1)
        {
            return "NAME TOO LONG";
        }
        file.name[n] = name[n];
        ++n;
    }
    file.name[n] = 0;
    const char *error = ahci_document(&file, 0);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < file.length; ++i)
    {
        uint8_t ch = file.bytes[i];
        if (ch != '\n' && (ch < 32 || ch > 126))
        {
            return "UNSUPPORTED TEXT - ASCII AND LF ONLY";
        }
    }
    doc.length = file.length;
    return 0;
#else
    return "NO DOCUMENT DISK";
#endif
}

/**
 * editor_run() - Own the console until exit or an open error
 *
 * @name: Root filename or empty string
 *
 * Return: Zero on exit or a shell message.
 */
const char *editor_run(const char *name)
{
    if (display_width() < 2 * LEFT + 48 * DISPLAY_CELL_WIDTH ||
        display_height() < 2 * TOP + 3 * STEP)
    {
        return "DISPLAY TOO SMALL";
    }
    const char *error = open_file(name);
    if (error)
    {
        return error;
    }
    view.width = (display_width() - 2 * LEFT) / DISPLAY_CELL_WIDTH;
    height = (display_height() - 2 * TOP) / STEP - 2;
    bottom = TOP + (height + 1) * STEP;
    first = 0;
    previous_rows = 0;
    display_clear_screen();
    editor_layout(&doc, &view);
    const char *message = file.warning ? file.warning :
                          (*name && !file.exists ? "NEW FILE" : "");
    for (;;)
    {
        render(message);
        unsigned key = keyboard_read_editor();
        if (key == KEY_ESCAPE)
        {
            if (!doc.modified)
            {
                return 0;
            }
            bars("DISCARD EDITS? Y/N");
            key = keyboard_read_editor();
            if (key == 'Y' || key == 'y')
            {
                return 0;
            }
            message = "";
            continue;
        }
        message = key == KEY_SAVE ? save() : editor_key(&doc, &view, key);
    }
}
