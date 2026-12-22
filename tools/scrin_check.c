/* Exercise the freestanding reader on a read-only host image. */
#include "scrin.h"
#include <inttypes.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* Read one complete bounded block. */
static const char *read_block(void *context, unsigned index, uint8_t *data)
{
    FILE *input = context;
    if (index >= SCRIN_BLOCKS ||
        fseek(input, (long)index * SCRIN_BLOCK_BYTES, SEEK_SET) ||
        fread(data, 1, SCRIN_BLOCK_BYTES, input) != SCRIN_BLOCK_BYTES)
    {
        return "READ ERROR";
    }
    return NULL;
}

/* List the root and verify all live payloads, including nested files. */
static int check(FILE *input)
{
    static struct scrin_volume volume;
    struct stat s;
    if (fstat(fileno(input), &s) || !S_ISREG(s.st_mode) ||
        s.st_size != SCRIN_BLOCKS * SCRIN_BLOCK_BYTES)
    {
        puts("UNSUPPORTED GEOMETRY");
        return 1;
    }
    const char *error = scrin_mount(&volume, read_block, input,
                                     s.st_size / SCRIN_BLOCK_BYTES);
    if (error)
    {
        puts(error);
        return 1;
    }
    printf("%c %" PRIu64 " READ ONLY", 'A' + volume.slot, volume.generation);
    if (volume.warning)
    {
        printf(" RECOVERY: %s", volume.warning);
    }
    putchar('\n');
    for (unsigned i = 1; i < SCRIN_RECORDS; i++)
    {
        const struct scrin_entry *e = volume.entries + i;
        if (e->type && !e->parent)
        {
            printf("%s %" PRIu64 " BYTES\n", e->name, e->length);
        }
        if (e->type == SCRIN_FILE)
        {
            error = scrin_verify_file(&volume, i, read_block, input);
            if (error)
            {
                printf("%s: %s\n", e->name, error);
                return 1;
            }
        }
    }
    printf("WELCOME.TXT ID %d\n", scrin_lookup(&volume, 0, "WELCOME.TXT"));
    return 0;
}

/* Open the source without any write capability. */
int main(int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: scrin-check IMAGE\n");
        return 2;
    }
    FILE *input = fopen(argv[1], "rb");
    if (!input)
    {
        perror(argv[1]);
        return 1;
    }
    int status = check(input);
    return fclose(input) ? 1 : status;
}
