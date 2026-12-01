# OPUS C style guide

Write C that is comfortable to read in an 80-column terminal.

- Aim to keep lines within 80 columns, including indentation. Wrap long
  declarations, expressions, and calls at natural breaks.
- Use four spaces per indentation level in C.
- Always put opening and closing braces on their own lines for readability.
- Use braces for every control-flow body, even when it has one statement.
- Place a brief comment explaining the function's purpose immediately above
  every function declaration and definition.
- Use `snake_case` for function names. Prefix public functions with their
  module name, as in `shell_run_once`. Declare private helpers `static`.
- Aim for at most three levels of block indentation. Count the function body
  as level one. Wrapped lines do not add a block level.
- When a block needs a fourth level, look for a simple case that can use an
  early `return` or `continue`, or extract a focused `static` helper with a
  name that describes its job.
