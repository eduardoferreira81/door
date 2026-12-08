/* Door M0: x86-64 UEFI entry and first kernel handoff. */
#include <stddef.h>
#include <stdint.h>

typedef void *Handle;
typedef uint64_t Status;
typedef uint64_t Uintn;
typedef Status (*GetMemoryMap)(Uintn *, void *, Uintn *, Uintn *, uint32_t *);
typedef Status (*ExitBootServices)(Handle, Uintn);
typedef struct {
    unsigned char header[24];
    void *raise_tpl, *restore_tpl, *allocate_pages, *free_pages;
    GetMemoryMap get_memory_map;
    void *other_services[21];
    ExitBootServices exit_boot_services;
} BootServices;
typedef struct {
    unsigned char prefix[96];
    BootServices *boot;
} SystemTable;
_Static_assert(offsetof(BootServices, get_memory_map) == 56, "UEFI layout");
_Static_assert(offsetof(BootServices, exit_boot_services) == 232, "UEFI layout");
_Static_assert(offsetof(SystemTable, boot) == 96, "UEFI layout");

#define INVALID_PARAMETER UINT64_C(0x8000000000000002)
static _Alignas(16) unsigned char memory_map[256 * 1024];
enum { COM1 = 0x3f8 };

static void outb(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void) {
    outb(COM1 + 1, 0);
    outb(COM1 + 3, 0x80);
    outb(COM1, 1);
    outb(COM1 + 1, 0);
    outb(COM1 + 3, 3);
    outb(COM1 + 2, 0xc7);
    outb(COM1 + 4, 0x03);
}

static void serial_write(const char *s) {
    while (*s) {
        unsigned wait = 100000;
        while (!(inb(COM1 + 5) & 0x20) && --wait) {}
        if (!wait) return;
        outb(COM1, (uint8_t)*s++);
    }
}

static __attribute__((noreturn)) void halt(void) {
    for (;;) __asm__ volatile("cli; hlt" ::: "memory");
}

static __attribute__((noreturn)) void door_kernel_main(void) {
    __asm__ volatile("cli" ::: "memory");
    serial_init();
    serial_write("DOOR_KERNEL_READY after ExitBootServices\r\n");
    halt();
}

Status efi_main(Handle image, SystemTable *system) {
    BootServices *boot = system->boot;
    for (unsigned attempt = 0; attempt != 2; ++attempt) {
        Uintn size = sizeof memory_map, key, descriptor_size;
        uint32_t descriptor_version;
        Status status = boot->get_memory_map(&size, memory_map, &key,
                                              &descriptor_size,
                                              &descriptor_version);
        if (status) {
            if (!attempt) return status;
            break;
        }
        status = boot->exit_boot_services(image, key);
        if (status == 0) door_kernel_main();
        if (status != INVALID_PARAMETER) break;
    }
    /* Firmware can have partially shut down after a failed exit. */
    serial_init();
    serial_write("DOOR_BOOT_FAILED\r\n");
    halt();
}
