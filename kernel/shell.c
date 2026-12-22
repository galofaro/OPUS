#include "shell.h"
#include "editor.h"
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

/* Draw a reply and return the row for the next prompt or message. */
static unsigned draw_reply(const char *text, unsigned x, unsigned y,
                           unsigned columns)
{
    unsigned used = 0;
#ifdef OPUS_TEST_SCRIN
    /* Mirror diagnostic replies to QEMU's optional debug console. */
    for (const char *p = text; *p; p++)
    {
        __asm__ volatile ("outb %0, $0xe9" : : "a"(*p));
    }
    __asm__ volatile ("outb %0, $0xe9" : : "a"((char)'\n'));
#endif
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
    return *text ? next_row(y) : y;
}

/* Only an explicit Y authorizes a reset. Enter defaults to cancellation. */
static int confirm_reboot(void)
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
    if (reply.action == SHELL_CONFIRM_REBOOT)
    {
        if (!confirm_reboot())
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
    shell_pci_report(output);
    unsigned width = (display_width() - prompt_x) / DISPLAY_CELL_WIDTH;
    prompt_y = draw_reply(output, prompt_x, prompt_y, width);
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

        int edit = shell_edit_name(command) != 0;
        unsigned limit = edit ? sizeof command - 1 : COMMAND_LIMIT;
        if (column < columns && column < limit)
        {
            command[column] = (char)ch;
            display_draw_char(ch, input_x + column * DISPLAY_CELL_WIDTH,
                              prompt_y);
            ++column;
            command[column] = '\0';
        }
        else if (edit)
        {
            overflow = 1;
        }
    }
}
