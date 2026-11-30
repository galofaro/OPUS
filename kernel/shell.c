#include "shell.h"
#include "display.h"
#include "keyboard.h"

enum
{
	PROMPT_Y = 56,
	ECHO_Y = 80,
	COMMAND_BUFFER_SIZE = 32
};

static void echo_command(const char command[], unsigned input_x)
{
	if (display_height() < ECHO_Y + DISPLAY_CELL_HEIGHT)
	{
		return;
	}

	for (unsigned i = 0; command[i] != '\0'; ++i)
	{
		unsigned x = input_x + i * DISPLAY_CELL_WIDTH;
		display_draw_char((unsigned char)command[i], x, ECHO_Y);
	}
}

static unsigned erase_last_char(char command[], unsigned column,
		unsigned input_x)
{
	if (column == 0)
	{
		return column;
	}

	--column;
	command[column] = '\0';
	display_clear_cell(input_x + column * DISPLAY_CELL_WIDTH, PROMPT_Y);
	return column;
}

void shell_run_once(unsigned prompt_x)
{
	display_draw_char('>', prompt_x, PROMPT_Y);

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
			echo_command(command, input_x);
			return;
		}

		if (ch == '\b')
		{
			column = erase_last_char(command, column, input_x);
			continue;
		}

		/*keep 1 byte for the terminator and keep reading at capacity*/
		if (column < columns && column < sizeof(command) - 1)
		{
			command[column] = (char)ch;
			display_draw_char(ch, input_x + column *
					DISPLAY_CELL_WIDTH, PROMPT_Y);
			++column;
			command[column] = '\0';
		}
	}
}
