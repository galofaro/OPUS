#include "shell.h"
#include "display.h"
#include "keyboard.h"
#include "shell_commands.h"

enum
{
    PROMPT_Y = 16,
    ROW_STEP = 24,
    COMMAND_BUFFER_SIZE = 32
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

/* Read commands and draw each reply at the shell prompt. */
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
    char output[SHELL_REPLY_SIZE];

	for (;;)
	{
		unsigned char ch = keyboard_read_char();

		if (ch == '\n')
		{
            struct shell_reply reply =
                shell_run_command(command, output, columns);
            unsigned next_y = prompt_y + ROW_STEP;
            if (reply.clear_screen)
            {
                display_clear_screen();
                next_y = PROMPT_Y;
            }

            unsigned used = 0;

            for (const char *p = reply.text; *p != '\0'; ++p)
            {
                if (*p == '\n' || used == columns)
                {
                    next_y += ROW_STEP;
                    used = 0;
                }

                if (next_y + DISPLAY_CELL_HEIGHT > display_height())
                {
                    display_scroll_up(PROMPT_Y, ROW_STEP);
                    next_y -= ROW_STEP;
                }
                
                if (*p == '\n')
                {
                    continue;
                }

                display_draw_char((unsigned char)*p, 
                        input_x + used * DISPLAY_CELL_WIDTH, next_y);
                ++used;
            }

            if (reply.text[0] != '\0')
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
