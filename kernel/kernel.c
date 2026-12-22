#include <limine.h>
#include "shell.h"
#include "invocation.h"
#include "display.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#include "x86_64/pic.h"
#include "x86_64/pit.h"
#ifdef OPUS_TEST_PCI
#include "x86_64/ahci.h"
#endif

/* The linker places out requests between these markers so Limine can find 
 * them at boot. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[]= LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

/* Prepare the display and interrupts before opening the shell. */
static void start_console(void)
{
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision))
    {
        return;
    }

    if (!memory_init() || !display_init())
    {
        return;
    }

    exceptions_init();
    pic_init();
    pit_init();
#ifdef OPUS_TEST_DF
    /* Reading the unmapped stack faults. Saving the page-fault frame
     * on that same page faults again, so the CPU must use IST1. */
    __asm__ volatile (
        "movabsq $0xffffc00000001000, %rsp\n\t"
        "opus_test_df_read:\n\t"
        "movb -8(%rsp), %al\n\t"
        "1: hlt\n\t"
        "jmp 1b"
    );
    __builtin_unreachable();
#endif
#ifdef OPUS_TEST_UNEXPECTED
    /* INT saves the address immediately after the instruction. */
    __asm__ volatile (
        "int $0xf0\n\t"
        "opus_test_unexpected_resume:\n\t"
        "nop"
        ::: "memory"
    );
#endif
#ifdef OPUS_TEST_UD2
    __asm__ volatile (
        "opus_test_ud2:\n\t"
        "ud2"
        ::: "memory"
    );
#endif

#if defined(OPUS_TEST_PCI) && !defined(OPUS_VIGIL_DISK)
    ahci_probe();
#endif
    /* Keep deliberate startup faults isolated from hardware interrupts. */
    int timer_enabled = pic_enable_timer();
    if (timer_enabled)
    {
        __asm__ volatile ("sti" ::: "memory");
    }

    invocation_show(timer_enabled);
    display_clear_screen();
    shell_run_once(16);
}

/* The loader will enter here in x86-64 kernel mode with a usable stack. */
_Noreturn void kernel_entry(void)
{
    __asm__ volatile ("cli");
    start_console();

    /* A failed console startup must not wake on every timer tick. */
    __asm__ volatile ("cli" ::: "memory");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}
