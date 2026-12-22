#include "scrin_document.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Test the kernel publisher in RAM. Source images are always read-only. */
static uint8_t image[SCRIN_BLOCKS][SCRIN_BLOCK_BYTES];
static struct scrin_volume volume;
static unsigned writes;
static unsigned fail_at;

/**
 * read_block() - Copy one simulated block
 *
 * @context: Unused
 * @index:   Block number
 * @data:    Destination
 *
 * Return: Zero on success.
 */
static const char *read_block(void *context, unsigned index, uint8_t *data)
{
    (void)context;
    assert(index < SCRIN_BLOCKS);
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
    return ++writes == fail_at ? "IO FAILURE" : 0;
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
}

/**
 * main() - Check replacement, capacity, retries and lost publication
 *
 * @argc: Argument count
 * @argv: Writable and nearly full fixture paths
 *
 * Return: Zero on success.
 */
int main(int argc, char **argv)
{
    assert(argc == 3);
    uint8_t data[SCRIN_BLOCK_BYTES];
    struct scrin_document file = { .name = "Test.txt", .bytes = data };
    load(argv[1]);
    assert(!visit(&file, 0) && !file.exists);
    memset(data, 'A', sizeof data);
    file.length = sizeof data;
    fail_at = 1;
    assert(!strcmp(visit(&file, 1), "IO FAILURE"));
    assert(!file.exists && file.length == sizeof data && data[4095] == 'A');
    assert(!visit(&file, 1));
    memset(data, 0, sizeof data);
    assert(!visit(&file, 0) && file.length == sizeof data);
    for (unsigned i = 0; i < sizeof data; ++i)
    {
        assert(data[i] == 'A');
    }
    file.length = 0;
    assert(!visit(&file, 1));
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
    fail_at = 20; /* Payload, invalidate, 16 table blocks, bitmap, header. */
    assert(!strcmp(visit(&file, 1), "SAVE STATUS UNCERTAIN"));
    assert(!strcmp(visit(&file, 1), "SAVE STATUS UNCERTAIN"));
    assert(writes == fail_at);
    puts("SCRIN document save, retry, full and uncertain status passed");
    return 0;
}
