#include "shell.h"
#include "display.h"
#include "keyboard.h"
#include "version.h"
#include "memory.h"

enum
{
	PROMPT_Y = 16,
	ROW_STEP = 24,
	COMMAND_BUFFER_SIZE = 32,
    MEMORY_REPLY_SIZE = 144,
    BYTES_PER_KIB = 1024
};

/* Match typed ASCII letters against a complete uppercase command name. */
static int command_equals(const char input[], const char expected[])
{
    unsigned i = 0;

    while (input[i] != '\0')
    {
        char ch = input[i];

        if (ch >= 'a' && ch <= 'z')
        {
            ch = (char)(ch - 'a' + 'A');
        }

        if (ch != expected[i])
        {
            return 0;
        }

        ++i;
    }

    return expected[i] == '\0';
}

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

/* Append a zero-terminated string and return the new end position. */
static char *append_text(char output[], const char text[])
{
    while (*text != '\0')
    {
        *output = *text;
        ++output;
        ++text;
    }

    *output = '\0';
    return output;
}

/* Append an unsigned decimal value and return the new end position. */
static char *append_unsigned_decimal(char output[], uint64_t value)
{
    char digits[20];
    unsigned count = 0;

    do
    {
        digits[count] = (char)('0' + value % 10);
        ++count;
        value /= 10;
    }
    while (value != 0);

    while (count != 0)
    {
        --count;
        *output = digits[count];
        ++output;
    }

    *output = '\0';
    return output;
}

/*Format the separately counted kernel, stack, and core sizes. */
static void format_memory_reply(char output[])
{
    uint64_t kernel_kib = memory_kernel_bytes() / BYTES_PER_KIB;
    uint64_t stack_kib = memory_stack_bytes() / BYTES_PER_KIB;
    uint64_t core_kib = kernel_kib + stack_kib;
    char *end = output;

    end = append_text(end, "KERNEL ");
    end = append_unsigned_decimal(end, kernel_kib);
    end = append_text(end, " KIB STACK ");
    end = append_unsigned_decimal(end, stack_kib);
    end = append_text(end, " KIB CORE ");
    end = append_unsigned_decimal(end, core_kib);
    end = append_text(end, " KIB FRAMEBUFFER ");
    end = append_unsigned_decimal(end, display_framebuffer_bytes());
    (void)append_text(end, " BYTES");
}

void shell_run_once(unsigned prompt_x)
{
    unsigned prompt_y = PROMPT_Y;
	display_draw_char('>', prompt_x, prompt_y);

	/*Reserve one cell for prompt and one for the following space */
	const unsigned input_x = prompt_x + 2 * DISPLAY_CELL_WIDTH;
	const unsigned columns =
		(display_width() - input_x) / DISPLAY_CELL_WIDTH;
	unsigned column = 0;
	char command[COMMAND_BUFFER_SIZE];
	command[0] = '\0';
    char memory_reply[MEMORY_REPLY_SIZE];

	for (;;)
	{
		unsigned char ch = keyboard_read_char();

		if (ch == '\n')
		{
            const char *reply = command;

            if (command_equals(command, "HELP"))
            {
                static const char help_list[] = "COMMANDS HELP VERSION MEMORY";
                reply = help_list;
            }
            else if (command_equals(command, "VERSION"))
            {
                reply = OPUS_VERSION_BANNER;
            }
            else if (command_equals(command, "MEMORY"))
            {
                format_memory_reply(memory_reply);
                reply = memory_reply;
            }
            else if (command[0] != '\0')
            {
                static const char unknown[] = "UNKNOWN COMMAND";

                reply = "X";
                if (columns >= sizeof(unknown) - 1)
                {
                    reply = unknown;
                }
            }    

            unsigned next_y = prompt_y + ROW_STEP;

            unsigned used = 0;

            for (const char *p = reply; *p != '\0'; ++p)
            {
                if (used == columns)
                {
                    next_y += ROW_STEP;
                    used = 0;
                }

                if (next_y + DISPLAY_CELL_HEIGHT > display_height())
                {
                    display_scroll_up(PROMPT_Y, ROW_STEP);
                    next_y -= ROW_STEP;
                }

                display_draw_char((unsigned char)*p, 
                        input_x + used * DISPLAY_CELL_WIDTH, next_y);
                ++used;
            }

            if (reply[0] != '\0')
            {
                next_y += ROW_STEP;
            }
            
            if (next_y + DISPLAY_CELL_HEIGHT > display_height())
            {
                display_scroll_up(PROMPT_Y, ROW_STEP);
                next_y -= ROW_STEP;
            }

            prompt_y = next_y;
            column = 0;
            command[0] = '\0';
            display_draw_char('>', prompt_x, prompt_y);
            continue;
        }

		if (ch == '\b')
		{
			column = erase_last_char(command, column, input_x, prompt_y);
			continue;
		}

		/*keep 1 byte for the terminator and keep reading at capacity*/
		if (column < columns && column < sizeof(command) - 1)
		{
			command[column] = (char)ch;
			display_draw_char(ch, input_x + column *
					DISPLAY_CELL_WIDTH, prompt_y);
			++column;
			command[column] = '\0';
		}
	}
}
