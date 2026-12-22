# OPUS C style guide

Write C that is comfortable to read in an 80-column terminal.

- Aim to keep lines within 80 columns, including indentation. Wrap long
  declarations, expressions, and calls at natural breaks.
- Use four spaces per indentation level in C.
- Always put opening and closing braces on their own lines for readability.
- Use braces for every control-flow body, even when it has one statement.
- Use `snake_case` for function names. Prefix public functions with their
  module name, as in `shell_run_once`. Declare private helpers `static`.
- Aim for at most three levels of block indentation. Count the function body
  as level one. Wrapped lines do not add a block level.
- When a block needs a fourth level, look for a simple case that can use an
  early `return` or `continue`, or extract a focused `static` helper with a
  name that describes its job.

## Comments

### Function documentation

Place a structured documentation comment immediately above every function
definition. Use the following format:

```c
/**
 * wait_clear() - Wait for register status bits to clear
 *
 * @dma:   Active DMA transfer context
 * @reg:   Register to poll
 * @mask:  Status bits that must clear
 *
 * Polls the specified register within a bounded polling budget.
 * Updates the transfer's polling statistics.
 *
 * Return: 1 if the specified bits clear, otherwise 0.
 */
```

- Begin with `/**` and a summary in the form `function_name() - Purpose`.
- Document each parameter in declaration order using `@parameter:`. Align
  descriptions using spaces, not tabs. Include units, valid ranges, and
  input or output responsibilities where relevant.
- Explain behavior, requirements, limitations, and side effects where they
  are not evident from the summary and parameter descriptions.
- Include a `Return:` section for every non-void function. Describe success
  and failure values where applicable. Omit this section for void functions.
- Separate documentation sections with a blank comment line (` *`).
  Omit sections that do not apply; do not add redundant prose.
- Retain a brief purpose comment immediately above function declarations
  in headers. Do not duplicate the full documentation from the definition.

### Implementation comments

- Use `/* ... */` for ordinary comments and reserve `/** ... */` for
  structured function documentation.
- Explain why code is written a particular way, especially non-obvious
  decisions, ordering requirements, assumptions, and invariants.
- Avoid comments that merely restate the code.
- Keep comments within 80 columns, including indentation and delimiters.
- Update affected comments when changing code so that documentation remains
  accurate.
