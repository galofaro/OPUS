#include "shell.h"
#include "display.h"
#include "keyboard.h"
#include "version.h"

enum
{
	PROMPT_Y = 16,
	ROW_STEP = 24,
	COMMAND_BUFFER_SIZE = 32
};

/*Return 1 when the entire input matches the expected command. */
static int command_equals(const char input[], const char expected[])
{
    unsigned i = 0;

    while (input[i] == expected[i])
    {
        if(input[i] == '\0')
        {
            return 1;
        }
        ++i;
    }

    return 0;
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

	for (;;)
	{
		unsigned char ch = keyboard_read_char();

		if (ch == '\n')
		{
            const char *reply = command;

            if (command_equals(command, "HELP"))
            {
                static const char help_list[] = "COMMANDS HELP VERSION";
                reply = help_list;
            }
            else if (command_equals(command, "VERSION"))
            {
                reply = OPUS_VERSION_BANNER;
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
