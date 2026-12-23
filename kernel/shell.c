#include "shell.h"
#if defined(OPUS_TEST_PCI) && !defined(OPUS_VIGIL_DISK)
#include "pci_report.h"
#endif
#include "editor.h"
#ifdef OPUS_VIGIL_DISK
#include "scrin_document.h"
#endif
#include "display.h"
#include "keyboard.h"
#include "shell_commands.h"
#include "x86_64/power.h"

enum
{
    PROMPT_Y = 16,
    ROW_STEP = 24,
    COMMAND_LIMIT = 31,
    COMMAND_BUFFER_SIZE = 5 + 63 + 1
};

/* Erase the last typed character and return the new input column. */
static unsigned erase_last_char(char command[], unsigned column,
		unsigned input_x, unsigned prompt_y)
{
	if (column == 0)
	{
		return column;
	}

	--column;
	command[column] = '\0';
	display_clear_cell(input_x + column * DISPLAY_CELL_WIDTH, prompt_y);
	return column;
}

/* Make room for the next line, scrolling only when necessary. */
static unsigned next_row(unsigned y)
{
    y += ROW_STEP;
    if (y + DISPLAY_CELL_HEIGHT > display_height())
    {
        display_scroll_up(PROMPT_Y, ROW_STEP);
        y -= ROW_STEP;
    }
    return y;
}

/**
 * draw_text() - Render a string without mirroring filenames or contents
 *
 * @text:    Terminated ASCII and LF
 * @x:       Left pixel position
 * @y:       Initial pixel row
 * @columns: Available cells per row
 *
 * Return: Pixel row for the next message.
 */
static unsigned draw_text(const char *text, unsigned x, unsigned y,
                          unsigned columns)
{
    unsigned used = 0;
    for (const char *p = text; *p != '\0'; ++p)
    {
        if (*p == '\n' || used == columns)
        {
            y = next_row(y);
            used = 0;
        }
        if (*p != '\n')
        {
            display_draw_char((unsigned char)*p, x + used * DISPLAY_CELL_WIDTH,
                              y);
            ++used;
        }
    }
    return used ? next_row(y) : y;
}

/**
 * draw_reply() - Mirror diagnostic messages and draw a shell reply
 *
 * @text:    Public reply
 * @x:       Left pixel position
 * @y:       Initial pixel row
 * @columns: Available cells per row
 *
 * Return: Pixel row for the next message.
 */
static unsigned draw_reply(const char *text, unsigned x, unsigned y,
                           unsigned columns)
{
#ifdef OPUS_TEST_SCRIN
    for (const char *p = text; *p; p++)
    {
        __asm__ volatile ("outb %0, $0xe9" : : "a"(*p));
    }
    __asm__ volatile ("outb %0, $0xe9" : : "a"((char)'\n'));
#endif
    return draw_text(text, x, y, columns);
}

#ifdef OPUS_VIGIL_DISK
/**
 * show_files() - List the current root or display one verified document
 *
 * @name:    Null for DIR, otherwise a root filename
 * @x:       Left pixel position
 * @y:       Initial pixel row
 * @columns: Available cells per row
 *
 * Return: Pixel row for the next prompt.
 */
static unsigned show_files(const char *name, unsigned x, unsigned y,
                           unsigned columns)
{
    if (name)
    {
        static uint8_t bytes[SCRIN_BLOCK_BYTES + 1];
        struct scrin_document file = { .bytes = bytes };
        const char *error = ahci_open_text(&file, name);
        if (error || !file.exists)
        {
            return draw_reply(error ? error : "FILE NOT FOUND", x, y, columns);
        }
        if (file.warning)
        {
            y = draw_reply(file.warning, x, y, columns);
        }
        bytes[file.length] = 0;
        return draw_text(file.length ? (const char *)bytes : "EMPTY FILE",
                         x, y, columns);
    }

    const struct scrin_volume *volume;
    const char *error = ahci_directory(&volume);
    if (error)
    {
        return draw_reply(error, x, y, columns);
    }
    if (volume->warning)
    {
        y = draw_reply("RECOVERY - READ ONLY", x, y, columns);
    }
    char line[SHELL_REPLY_SIZE];
    unsigned count = 0;
    for (unsigned i = 1; i < SCRIN_RECORDS; ++i)
    {
        if (shell_scrin_entry(i, line))
        {
            y = draw_text(line, x, y, columns);
            ++count;
        }
    }
    return count ? y : draw_reply("EMPTY DIRECTORY", x, y, columns);
}
#endif

/**
 * confirm_power() - Require an explicit Y before reboot or shutdown
 *
 * Return: One for Y, zero for N or Enter.
 */
static int confirm_power(void)
{
    for (;;)
    {
        unsigned char ch = keyboard_read_char();
        if (ch == 'y' || ch == 'Y')
        {
            return 1;
        }
        if (ch == 'n' || ch == 'N' || ch == '\n')
        {
            return 0;
        }
    }
}

/* Apply display actions and keep the normal prompt on cancellation or failure. */
static unsigned show_reply(struct shell_reply reply, unsigned x, unsigned y,
                           unsigned columns)
{
    if (reply.action == SHELL_DIR || reply.action == SHELL_TYPE)
    {
#ifdef OPUS_VIGIL_DISK
        const char *name = reply.action == SHELL_DIR ? 0 : reply.text;
        return show_files(name, x, next_row(y), columns);
#else
        return draw_reply("NO DOCUMENT DISK", x, next_row(y), columns);
#endif
    }
    if (reply.action == SHELL_EDIT)
    {
        const char *error = editor_run(reply.text);
        if (error)
        {
            return draw_reply(error, x, next_row(y), columns);
        }
        display_clear_screen();
        return PROMPT_Y;
    }
    if (reply.action == SHELL_CLEAR)
    {
        display_clear_screen();
        return PROMPT_Y;
    }

    y = draw_reply(reply.text, x, next_row(y), columns);
    if (reply.action == SHELL_CONFIRM_SHUTDOWN)
    {
        if (!confirm_power())
        {
            return draw_reply("SHUTDOWN CANCELLED", x, y, columns);
        }
#ifdef OPUS_VIGIL_DISK
        if (!ahci_shutdown_ready())
        {
            return draw_reply("SHUTDOWN BLOCKED - DISK FLUSH UNCONFIRMED",
                              x, y, columns);
        }
#endif
        return draw_reply(power_shutdown(), x, y, columns);
    }
    if (reply.action == SHELL_CONFIRM_REBOOT)
    {
        if (!confirm_power())
        {
            return draw_reply("REBOOT CANCELLED", x, y, columns);
        }
        y = draw_reply("REBOOTING...", x, y, columns);
        power_reboot();
        return draw_reply("REBOOT FAILED", x, y, columns);
    }
    return y;
}

/* Read commands and draw each reply at the shell prompt. */
void shell_run_once(unsigned prompt_x)
{
    unsigned prompt_y = PROMPT_Y;
    char output[SHELL_REPLY_SIZE];
#if defined(OPUS_TEST_PCI) && !defined(OPUS_VIGIL_DISK)
    char report[1536];
    struct format_buffer buffer;
    format_init(&buffer, report, sizeof report);
    pci_report(&buffer);
    const char *text = buffer.failed ? "PCI REPORT TOO LONG" : report;
    unsigned width = (display_width() - prompt_x) / DISPLAY_CELL_WIDTH;
    prompt_y = draw_reply(text, prompt_x, prompt_y, width);
#ifdef OPUS_TEST_SCRIN
    for (unsigned i = 1; i < SCRIN_RECORDS; i++)
    {
        if (shell_scrin_entry(i, output))
        {
            prompt_y = draw_reply(output, prompt_x, prompt_y, width);
        }
    }
#endif
#endif
	display_draw_char('>', prompt_x, prompt_y);

	/*Reserve one cell for prompt and one for the following space */
	const unsigned input_x = prompt_x + 2 * DISPLAY_CELL_WIDTH;
	const unsigned columns =
		(display_width() - input_x) / DISPLAY_CELL_WIDTH;
	unsigned column = 0;
    int overflow = 0;
    char command[COMMAND_BUFFER_SIZE];
	command[0] = '\0';
	for (;;)
	{
		unsigned char ch = keyboard_read_char();

		if (ch == '\n')
		{
            struct shell_reply reply = overflow ?
                (struct shell_reply){ .text = "NAME TOO LONG" } :
                shell_run_command(command, output, columns);
            overflow = 0;
            prompt_y = show_reply(reply, input_x, prompt_y, columns);
            column = 0;
            command[0] = '\0';
            display_draw_char('>', prompt_x, prompt_y);
            continue;
        }

		if (ch == '\b')
		{
            overflow = 0;
			column = erase_last_char(command, column, input_x, prompt_y);
			continue;
		}

        int file_command = shell_file_name(command, "EDIT") ||
                           shell_file_name(command, "TYPE");
        unsigned limit = file_command ? sizeof command - 1 : COMMAND_LIMIT;
        if (column < columns && column < limit)
        {
            command[column] = (char)ch;
            display_draw_char(ch, input_x + column * DISPLAY_CELL_WIDTH,
                              prompt_y);
            ++column;
            command[column] = '\0';
        }
        else if (file_command)
        {
            overflow = 1;
        }
    }
}
