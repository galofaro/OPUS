#include "scrin_checks.h"

/* The phase counts successful flushes before the simulated error. */
enum operation { WRITE, FLUSH, READ, TORN };
enum result { INTACT, RECOVER, UNCERTAIN_OLD, UNCERTAIN_NEW };

struct boundary
{
    const char *name;
    unsigned phase;
    enum operation operation;
    unsigned block;
    enum result result;
};

static const struct boundary cases[] =
{
    {"DATA WRITE",      0, WRITE, 24, INTACT},
    {"DATA FLUSH",      0, FLUSH, 24, INTACT},
    {"DATA READBACK",   1, READ,  23, INTACT},
    {"RETIRE WRITE",    1, WRITE,  0, INTACT},
    {"RETIRE FLUSH",    1, FLUSH,  0, RECOVER},
    {"RETIRE READBACK", 2, READ,   0, RECOVER},
    {"BITMAP WRITE",    2, WRITE,  1, RECOVER},
    {"DIRECTORY WRITE", 2, WRITE,  3, RECOVER},
    {"METADATA FLUSH",  2, FLUSH, 17, RECOVER},
    {"METADATA READ",   3, READ,   2, RECOVER},
    {"HEADER WRITE",    3, WRITE,  0, UNCERTAIN_OLD},
    {"HEADER TORN",     3, TORN,   0, UNCERTAIN_OLD},
    {"HEADER FLUSH",    3, FLUSH,  0, UNCERTAIN_NEW},
    {"HEADER READBACK", 4, READ,   0, UNCERTAIN_NEW},
    {"FINAL REMOUNT",   4, READ,   1, UNCERTAIN_NEW}
};

_Static_assert(OPUS_TEST_SCRIN_FAULT >= 1 &&
               OPUS_TEST_SCRIN_FAULT <= sizeof cases / sizeof cases[0],
               "Unknown SCRIN fault");

static const struct boundary *const fault = &cases[OPUS_TEST_SCRIN_FAULT - 1];
static const char injected[] = "INJECTED I/O ERROR";

struct attempt
{
    scrin_reader read;
    scrin_writer write;
    void *context;
    unsigned phase;
    int failed;
    int retried;
};

/**
 * scrin_fault_name() - Identify the selected failure boundary
 *
 * Return: The operation shown on the diagnostic screen.
 */
const char *scrin_fault_name(void)
{
    return fault->name;
}

/**
 * scrin_fault_status() - Describe the checked result before recovery
 *
 * Return: The status expected at this boundary, independent of remount.
 */
const char *scrin_fault_status(void)
{
    return fault->result >= UNCERTAIN_OLD ? scrin_uncertain : "SAVE FAILED";
}

/**
 * fault_read() - Interrupt a selected verification read
 *
 * @context:  Single save attempt
 * @block:    Volume-relative source block
 * @out:      Destination for a successful read
 *
 * Return: Injected error or the underlying reader's result.
 */
static const char *fault_read(void *context, unsigned block, uint8_t *out)
{
    struct attempt *a = context;
    if (!a->failed && fault->operation == READ &&
        a->phase == fault->phase && block == fault->block)
    {
        a->failed = 1;
        return injected;
    }
    return a->read(a->context, block, out);
}

/**
 * fault_write() - Simulate one lost write, torn sector or failed flush
 *
 * @context:  Single save attempt
 * @block:    Guarded volume-relative destination
 * @data:     Source block or header sector
 * @flush:    Flush requested after this transfer
 *
 * A failed flush delivers the data but withholds the flush command.
 * The torn case delivers only the first 100 bytes over the retired header.
 * All delivered writes pass through the original AHCI range checks.
 *
 * Return: Zero on success, an injected failure or an actual I/O error.
 */
static const char *fault_write(void *context, unsigned block,
                               const uint8_t *data, int flush)
{
    struct attempt *a = context;
    if (a->failed)
    {
        a->retried = 1;
        return "WRITE AFTER FAILURE";
    }
    int hit = a->phase == fault->phase && block == fault->block;
    if (hit && fault->operation == WRITE)
    {
        a->failed = 1;
        return injected;
    }
    /* Boot diagnostics are serial. The untouched suffix stays zero. */
    static uint8_t sector[512];
    int torn = hit && fault->operation == TORN;
    if (torn)
    {
        for (unsigned i = 0; i < 100; ++i)
        {
            sector[i] = data[i];
        }
        data = sector;
    }
    int fail = torn || (hit && flush && fault->operation == FLUSH);
    const char *error = a->write(a->context, block, data, flush && !fail);
    if (error)
    {
        return error;
    }
    if (fail)
    {
        a->failed = 1;
        return injected;
    }
    a->phase += flush != 0;
    return 0;
}

/**
 * check_contents() - Check the selected file and the caller's edit
 *
 * @v:        Remounted read-only index
 * @read:     Unmodified block reader
 * @context:  Live device
 * @edit:     Caller-owned 4,097 bytes retained through recovery
 *
 * Return: Zero on exact matches or the first failed check.
 */
static const char *check_contents(struct scrin_volume *v, scrin_reader read,
                                  void *context, const uint8_t *edit)
{
    uint8_t saved[SCRIN_BLOCK_BYTES + 1];
    uint8_t guard = 0xa5;
    if (scrin_lookup(v, 0, "Welcome.txt") != 1 ||
        scrin_lookup(v, 0, "Version.txt") != 2 ||
        scrin_lookup(v, 0, "Boundary.txt") != 3 ||
        scrin_lookup(v, 0, "Empty.txt") != 4 ||
        v->entries[3].length != sizeof saved || v->entries[4].length ||
        scrin_verify_file(v, 1, read, context) ||
        scrin_verify_file(v, 2, read, context) ||
        scrin_read_file(v, 4, read, context, &guard, 0) || guard != 0xa5)
    {
        return "RECOVERY FILE CHECK FAILED";
    }
    const char *error = scrin_read_file(v, 3, read, context, saved, sizeof saved);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < sizeof saved; ++i)
    {
        unsigned old = i == SCRIN_BLOCK_BYTES ? '!' : 'A' + i % 26;
        unsigned next = i == SCRIN_BLOCK_BYTES ? '?' : 'a' + i % 26;
        if (edit[i] != next || saved[i] != (v->slot ? old : next))
        {
            return "RECOVERY CONTENT MISMATCH";
        }
    }
    return 0;
}

/**
 * scrin_check_fault() - Attempt A7 once and establish the surviving state
 *
 * @v:        B6 index, replaced by the remount result
 * @space:    Two validated source maps, invalidated after failure
 * @read:     Guarded block reader
 * @write:    Guarded block writer
 * @context:  Live disposable device
 * @edit:     Caller-owned 4,097-byte replacement
 *
 * Return: Zero only for the exact injected error and verified recovery.
 */
const char *scrin_check_fault(struct scrin_volume *v, struct scrin_space *space,
                              scrin_reader read, scrin_writer write,
                              void *context, const uint8_t *edit)
{
    struct attempt a = {.read = read, .write = write, .context = context};
    const char *error = scrin_publish(v, space, fault_read, fault_write, &a,
                                      edit);
    space->generation = 0;
    if (!a.failed || a.retried)
    {
        return a.retried ? "ILLEGAL RETRY" : (error ? error : "FAULT NOT HIT");
    }
    int uncertain = fault->result >= UNCERTAIN_OLD;
    if (error != (uncertain ? scrin_uncertain : injected))
    {
        return "WRONG SAVE STATUS";
    }
    error = scrin_mount(v, read, context, SCRIN_BLOCKS);
    if (error)
    {
        return error;
    }
    int published = fault->result == UNCERTAIN_NEW;
    int degraded = fault->result == RECOVER || fault->result == UNCERTAIN_OLD;
    if (v->slot != (unsigned)!published || v->generation != 6u + published ||
        (v->warning != 0) != degraded)
    {
        return "UNEXPECTED RECOVERY STATE";
    }
    return check_contents(v, read, context, edit);
}
