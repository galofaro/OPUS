#include "scrin_document.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Test the kernel publisher in RAM. Source images are always read-only. */
static uint8_t image[SCRIN_BLOCKS][SCRIN_BLOCK_BYTES];
static struct scrin_volume volume;
static unsigned writes;
static unsigned fail_at;
static int fail_readback;

/**
 * read_block() - Copy one simulated block
 *
 * @context: Unused
 * @index:   Block number
 * @data:    Destination
 *
 * Return: Zero or a one-shot error on the selected write's readback.
 */
static const char *read_block(void *context, unsigned index, uint8_t *data)
{
    (void)context;
    assert(index < SCRIN_BLOCKS);
    if (fail_readback && writes == fail_at)
    {
        fail_readback = 0;
        return "IO FAILURE";
    }
    memcpy(data, image[index], SCRIN_BLOCK_BYTES);
    return 0;
}

/**
 * write_block() - Simulate a durable write or a lost acknowledgement
 *
 * @context: Unused
 * @index:   Block number
 * @data:    Block contents
 *
 * Return: Zero or simulated error.
 */
static const char *write_block(void *context, unsigned index,
                               const uint8_t *data)
{
    (void)context;
    assert(index < SCRIN_BLOCKS);
    unsigned size = index == 0 || index == SCRIN_BLOCKS - 1 ?
                    512 : SCRIN_BLOCK_BYTES;
    memcpy(image[index], data, size);
    ++writes;
    return !fail_readback && writes == fail_at ? "IO FAILURE" : 0;
}

/**
 * visit() - Run a fresh mount and one file operation
 *
 * @file: Current document
 * @save: Nonzero for publication
 *
 * Return: Zero or an error.
 */
static const char *visit(struct scrin_document *file, int save)
{
    struct scrin_device device =
    {
        .read = read_block,
        .write = write_block
    };
    return scrin_document_io(&volume, &device, file, save);
}

/**
 * load() - Read a fixture into the simulated disk
 *
 * @path: Existing fixture
 */
static void load(const char *path)
{
    FILE *stream = fopen(path, "rb");
    assert(stream && fread(image, sizeof image, 1, stream) == 1);
    assert(fclose(stream) == 0);
    writes = 0;
    fail_at = 0;
    fail_readback = 0;
}

/**
 * check_replacement() - Interrupt a replacement before publication
 *
 * @path:     Writable fixture with Version.txt containing B
 * @step:     Write number to interrupt, starting at one
 * @readback: Fail verification instead of the write acknowledgement
 *
 * Keep separate buffers so reopening the old file cannot hide a lost edit.
 */
static void check_replacement(const char *path, unsigned step, int readback)
{
    uint8_t edit[SCRIN_BLOCK_BYTES];
    uint8_t saved[SCRIN_BLOCK_BYTES];
    struct scrin_document file = { .name = "Version.txt", .bytes = edit };
    struct scrin_document reopened = { .name = "Version.txt", .bytes = saved };
    load(path);
    assert(!visit(&file, 0) && file.length == 1 && edit[0] == 'B');
    edit[0] = 'C';
    fail_at = step;
    fail_readback = readback;
    const char *error = visit(&file, 1);
    assert(error && !strcmp(error, "IO FAILURE") && writes == step);
    assert(!fail_readback && file.length == 1 && edit[0] == 'C');
    assert(!visit(&reopened, 0) && reopened.length == 1 && saved[0] == 'B');
    assert(volume.generation == 4 && !!reopened.warning == (step >= 2));
}

/**
 * main() - Check replacement, capacity, retries and lost publication
 *
 * @argc: Argument count
 * @argv: Writable, nearly full and read-only root fixture paths
 *
 * Return: Zero on success.
 */
int main(int argc, char **argv)
{
    assert(argc == 4);
    uint8_t data[SCRIN_BLOCK_BYTES];
    struct scrin_document file = { .name = "Test.txt", .bytes = data };
    load(argv[3]);
    assert(!visit(&file, 0) && !file.exists && volume.entries[0].read_only);
    file.length = 1;
    data[0] = 'X';
    const char *error = visit(&file, 1);
    assert(error && !strcmp(error, "READ ONLY"));
    assert(!writes && !file.exists && file.length == 1 && data[0] == 'X');
    assert(!visit(&file, 0) && !file.exists);

    /* Payload, inactive header, directory blocks and bitmap precede commit. */
    const unsigned publication = SCRIN_RESERVED + 2;
    for (unsigned step = 1; step < publication; ++step)
    {
        check_replacement(argv[1], step, 0);
        check_replacement(argv[1], step, 1);
    }
    puts("Read-only root and replacement failure checks passed");

    load(argv[1]);
    assert(!visit(&file, 0) && !file.exists);
    memset(data, 'A', sizeof data);
    file.length = sizeof data;
    fail_at = 1;
    assert(!strcmp(visit(&file, 1), "IO FAILURE"));
    assert(!file.exists && file.length == sizeof data && data[4095] == 'A');
    assert(!visit(&file, 1));
    struct scrin_document conflict = { .name = "test.TXT", .bytes = data };
    unsigned committed = writes;
    assert(!strcmp(visit(&conflict, 1), "FILE EXISTS") && writes == committed);
    struct scrin_document stale = file;
    memset(data, 0, sizeof data);
    assert(!visit(&file, 0) && file.length == sizeof data);
    for (unsigned i = 0; i < sizeof data; ++i)
    {
        assert(data[i] == 'A');
    }
    file.length = 0;
    assert(!visit(&file, 1));
    committed = writes;
    assert(!strcmp(visit(&stale, 1), "FILE CHANGED") && writes == committed);
    assert(!visit(&file, 0) && file.exists && !file.length);

    load(argv[2]);
    assert(!visit(&file, 0) && !file.exists);
    file.length = 1;
    assert(!visit(&file, 1));
    unsigned before = writes;
    data[0] = 'B';
    assert(!strcmp(visit(&file, 1), "DISK FULL"));
    assert(before == writes && data[0] == 'B');
    assert(!visit(&file, 0) && data[0] == 'A');

    load(argv[1]);
    assert(!visit(&file, 0));
    file.length = 1;
    fail_at = publication;
    assert(!strcmp(visit(&file, 1), "SAVE STATUS UNCERTAIN"));
    assert(!strcmp(visit(&file, 1), "SAVE STATUS UNCERTAIN"));
    assert(writes == fail_at);
    assert(!visit(&file, 0) && file.exists && file.length == 1 && data[0] == 'A');
    puts("SCRIN document save, retry, full and uncertain status passed");
    return 0;
}
