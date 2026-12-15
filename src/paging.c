/* Copy the current OVMF translations into Door-owned paging structures. */
#include "task_journal.h"
#include "page_pool.h"
#include "paging.h"
#include "user_layout.h"
#include "segments.h"
#include "timer.h"

enum {
    PAGE_PRESENT = 1, PAGE_WRITE = 2, PAGE_USER = 4, PAGE_LARGE = 1 << 7, TABLE_ENTRIES = 512,
    ALIAS_SLOT = 256, CR4_PGE = 1 << 7, CR4_LA57 = 1 << 12, CR4_PCIDE = 1 << 17,
    EFER_MSR = 0xc0000080u, EFER_NXE = 1 << 11,
    CR3_CACHE_BITS = (1 << 3) | (1 << 4)
};
#define PHYSICAL_FRAME_MASK UINT64_C(0x000ffffffffff000)
#define TEST_ALIAS UINT64_C(0xffff800000000000)
#define PAGE_NX (UINT64_C(1) << 63)
#define TEST_FIRST UINT64_C(0x444f4f5250414745)
#define TEST_SECOND UINT64_C(0x0123456789abcdef)
_Static_assert(TABLE_ENTRIES * sizeof(uint64_t) == DOOR_PAGE_SIZE, "table size");
_Static_assert(((TEST_ALIAS >> 39) & 511u) == ALIAS_SLOT, "alias root index");

static uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr3, %0" : "=r"(value) : : "memory");
    return value;
}

static void write_cr3(uint64_t value) {
    __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory");
}

typedef struct {
    uintptr_t base;
    size_t used;
} TableArena;

static volatile uint64_t *alloc_frame(TableArena *pool) {
    if (pool->used == DOOR_TABLE_PAGES) return 0;
    const uintptr_t frame = pool->base + pool->used++ * DOOR_PAGE_SIZE;
    volatile uint64_t *page = (volatile uint64_t *)frame;
    for (unsigned i = 0; i < TABLE_ENTRIES; ++i) page[i] = 0;
    return page;
}

static bool is_leaf(uint64_t item, unsigned level) {
    return level == 1 || (level < 4 && (item & PAGE_LARGE));
}

static volatile uint64_t *copy_table(TableArena *pool, uintptr_t from,
                                     unsigned level, uintptr_t parents[4]) {
    /* The bounded OVMF target provides identity access to the old tables. */
    if (!from || from >= (UINT64_C(1) << 47) ||
        (from >= pool->base && from - pool->base < DOOR_TABLE_PAGES * DOOR_PAGE_SIZE))
        return 0;
    for (unsigned i = level; i < 4; ++i)
        if (parents[i] == from) return 0;
    parents[level - 1] = from;
    const volatile uint64_t *old = (const volatile uint64_t *)from;
    volatile uint64_t *page = alloc_frame(pool);
    if (!page) return 0;
    for (unsigned i = 0; i < TABLE_ENTRIES; ++i) {
        const uint64_t item = old[i];
        if (!(item & PAGE_PRESENT)) continue;
        if (level == 4 && (item & PAGE_LARGE)) return 0;
        if (is_leaf(item, level)) {
            /* Keep permissions, physical targets and cache attributes. */
            page[i] = item;
            continue;
        }
        volatile uint64_t *child = copy_table(pool, item & PHYSICAL_FRAME_MASK,
                                              level - 1, parents);
        if (!child) return 0;
        page[i] = (item & ~PHYSICAL_FRAME_MASK) | (uintptr_t)child;
    }
    return page;
}

static bool owned_tree(const TableArena *pool, uintptr_t frame, unsigned level) {
    if (frame < pool->base || frame - pool->base >= pool->used * DOOR_PAGE_SIZE)
        return false;
    const volatile uint64_t *page = (const volatile uint64_t *)frame;
    if (level == 1) return true;
    for (unsigned i = 0; i < TABLE_ENTRIES; ++i) {
        const uint64_t item = page[i];
        if ((item & PAGE_PRESENT) && !is_leaf(item, level) &&
            !owned_tree(pool, item & PHYSICAL_FRAME_MASK, level - 1))
            return false;
    }
    return true;
}

static uint64_t entry(volatile uint64_t *frame) {
    return (uintptr_t)frame | PAGE_PRESENT | PAGE_WRITE;
}

bool door_install_paging_and_test(uintptr_t arena, size_t *used_frames) {
    if (!arena || (arena & (DOOR_PAGE_SIZE - 1)) ||
        arena > (UINT64_C(1) << 47) - DOOR_TABLE_PAGES * DOOR_PAGE_SIZE ||
        !used_frames) return false;
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if (cr4 & (CR4_LA57 | CR4_PCIDE)) return false;
    const uint64_t original = read_cr3();
    const uintptr_t old_base = (uintptr_t)(original & PHYSICAL_FRAME_MASK);
    if (!old_base || (original & ~(PHYSICAL_FRAME_MASK | CR3_CACHE_BITS)))
        return false;
    TableArena pool = {arena, 0};
    uintptr_t parents[4];
    volatile uint64_t *root = copy_table(&pool, old_base, 4, parents);
    *used_frames = pool.used;
    if (!root || (root[ALIAS_SLOT] & PAGE_PRESENT)) return false;
    volatile uint64_t *pdpt = alloc_frame(&pool);
    volatile uint64_t *directory = alloc_frame(&pool);
    volatile uint64_t *table = alloc_frame(&pool);
    volatile uint64_t *backing = alloc_frame(&pool);
    *used_frames = pool.used;
    if (!pdpt || !directory || !table || !backing) return false;

    uint32_t efer_low, efer_high;
    __asm__ volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high) : "c"(EFER_MSR));
    root[ALIAS_SLOT] = entry(pdpt);
    pdpt[0] = entry(directory);
    directory[0] = entry(table);
    table[0] = entry(backing) | ((efer_low & EFER_NXE) ? PAGE_NX : 0);
    const uint64_t next = (uintptr_t)root | (original & CR3_CACHE_BITS);

    if (!owned_tree(&pool, (uintptr_t)root, 4)) return false;
    /* Revalidate inherited translations through the new tables, even when
       OVMF marked its translations global. */
    if (cr4 & CR4_PGE) {
        const uint64_t no_global = cr4 & ~(uint64_t)CR4_PGE;
        __asm__ volatile("mov %0, %%cr4" : : "r"(no_global) : "memory");
    }
    write_cr3(next);
    if (cr4 & CR4_PGE)
        __asm__ volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
    if ((read_cr3() & PHYSICAL_FRAME_MASK) != (uintptr_t)root) return false;
    volatile uint64_t *alias = (volatile uint64_t *)(uintptr_t)TEST_ALIAS;
    backing[0] = TEST_FIRST;
    if (alias[0] != TEST_FIRST) return false;
    alias[TABLE_ENTRIES - 1] = TEST_SECOND;
    if (backing[TABLE_ENTRIES - 1] != TEST_SECOND) return false;
    *used_frames = pool.used;
    return true;
}

bool door_writable_identity_range(uintptr_t first, unsigned pages) {
    const uint64_t limit = UINT64_C(0x100000000);
    if (!first || (first & (DOOR_PAGE_SIZE - 1u)) || first >= limit ||
        !pages || pages > (limit - first) / DOOR_PAGE_SIZE)
        return false;
    const uintptr_t root = (uintptr_t)(read_cr3() & PHYSICAL_FRAME_MASK);
    if (!root) return false;
    for (unsigned i = 0; i < pages; ++i) {
        const uintptr_t address = first + (uintptr_t)i * DOOR_PAGE_SIZE;
        uintptr_t frame = root;
        for (unsigned level = 4; level; --level) {
            const unsigned shift = 12 + (level - 1) * 9;
            const volatile uint64_t *entries = (const volatile uint64_t *)frame;
            const uint64_t item = entries[(address >> shift) & (TABLE_ENTRIES - 1u)];
            if ((item & (PAGE_PRESENT | PAGE_WRITE)) != (PAGE_PRESENT | PAGE_WRITE))
                return false;
            frame = (uintptr_t)(item & PHYSICAL_FRAME_MASK);
            if (is_leaf(item, level)) {
                const uintptr_t mask = ((uintptr_t)1 << shift) - 1;
                if (((frame & ~mask) | (address & mask)) != address) return false;
                break;
            }
            if (!frame) return false;
        }
    }
    return true;
}

uintptr_t door_user_resume_stack;
volatile DoorUserFault door_user_fault;
_Static_assert(offsetof(DoorUserFault, vector) == 0 &&
               offsetof(DoorUserFault, error) == 8 &&
               offsetof(DoorUserFault, rip) == 16 &&
               offsetof(DoorUserFault, address) == 24, "assembly user-fault report");
volatile uint32_t door_user_syscall_count;
_Alignas(16) unsigned char door_kernel_fx[512];
_Alignas(16) const unsigned char door_clean_fx[512] = {
    [0] = 0x7f, [1] = 0x03, /* x87 default control word; all tags empty. */
    [24] = 0x80, [25] = 0x1f /* default MXCSR */
};

static bool legacy_fx_ready(void) {
    enum { CR0_EM = 1 << 2, CR0_TS = 1 << 3,
           CR4_OSFXSR = 1 << 9, CR4_OSXSAVE = 1 << 18 };
    uint64_t cr0, cr4;
    uint32_t a, b, c, d;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                              : "0"(1u), "2"(0u));
    const uint32_t required = (1u << 24) | (1u << 25) | (1u << 26); /* FXSR, SSE, SSE2 */
    if ((cr0 & (CR0_EM | CR0_TS)) || !(cr4 & CR4_OSFXSR) ||
        (d & required) != required)
        return false;
    /* FXSAVE is sufficient only when there is no enabled extended state. */
    if (cr4 & CR4_OSXSAVE) {
        __asm__ volatile("xgetbv" : "=a"(a), "=d"(d) : "c"(0u));
        if (d || (a & ~3u)) return false;
    }
    return true;
}
extern const unsigned char door_user_blob[], door_user_blob_end[];
extern const unsigned char door_user_fault_blob[], door_user_fault_blob_end[];
extern unsigned door_enter_user_probe(uintptr_t instruction, uintptr_t stack);
extern void door_user_gate_arm(bool armed);

_Static_assert((DOOR_USER_TEXT >> 39) == DOOR_USER_SLOT, "user root index");
_Static_assert(DOOR_USER_STACK_TOP - DOOR_USER_TEXT == 2 * DOOR_PAGE_SIZE, "user image");

static bool enable_nx(void) {
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                              : "0"(UINT32_C(0x80000000)), "2"(0u));
    if (a < UINT32_C(0x80000001)) return false;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                              : "0"(UINT32_C(0x80000001)), "2"(0u));
    if (!(d & (1u << 20))) return false;
    __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(EFER_MSR));
    if (!(a & EFER_NXE))
        __asm__ volatile("wrmsr" : : "a"(a | EFER_NXE), "d"(d), "c"(EFER_MSR) : "memory");
    return true;
}


enum { TASK_LEAF_LIMIT = 6, ROOT = 0, PDPT, DIRECTORY, TABLE, TEXT, STACK, FRAME_COUNT,
       DATA_FRAME = FRAME_COUNT,
       FRAME_CAPACITY = FRAME_COUNT + 1 + 2 + TASK_LEAF_LIMIT - 1 };
typedef struct {
    volatile uint64_t *frames[FRAME_CAPACITY];
    unsigned allocated;
} TaskImage;

static bool prepare_task_image(TaskImage *image, PagePool *pool, uint64_t kernel_cr3,
                               const unsigned char *code, const unsigned char *end) {
    const uintptr_t start = (uintptr_t)code, stop = (uintptr_t)end;
    const volatile uint64_t *kernel_root =
        (const volatile uint64_t *)(uintptr_t)(kernel_cr3 & PHYSICAL_FRAME_MASK);
    if (!kernel_root || (kernel_root[DOOR_USER_SLOT] & PAGE_PRESENT) ||
        stop <= start || stop - start > DOOR_PAGE_SIZE)
        return false;
    volatile uint64_t **frames = image->frames;
    while (image->allocated < FRAME_COUNT) {
        const uintptr_t frame = pool_alloc(pool);
        if (!frame) return false;
        frames[image->allocated++] = (volatile uint64_t *)frame;
        for (unsigned j = 0; j < TABLE_ENTRIES; ++j)
            ((volatile uint64_t *)frame)[j] = 0;
    }
    for (unsigned j = 0; j < TABLE_ENTRIES; ++j)
        frames[ROOT][j] = kernel_root[j] & ~(uint64_t)PAGE_USER;
    frames[ROOT][DOOR_USER_SLOT] = entry(frames[PDPT]) | PAGE_USER;
    frames[PDPT][0] = entry(frames[DIRECTORY]) | PAGE_USER;
    frames[DIRECTORY][0] = entry(frames[TABLE]) | PAGE_USER;
    frames[TABLE][0] = (uintptr_t)frames[TEXT] | PAGE_PRESENT | PAGE_USER;
    frames[TABLE][1] = entry(frames[STACK]) | PAGE_USER | PAGE_NX;
    for (uintptr_t j = 0; j < stop - start; ++j)
        ((volatile unsigned char *)frames[TEXT])[j] = code[j];
    return true;
}

static bool release_task_image(TaskImage *image, PagePool *pool) {
    bool success = true;
    while (image->allocated) {
        volatile uint64_t *frame = image->frames[--image->allocated];
        for (unsigned j = 0; j < TABLE_ENTRIES; ++j) frame[j] = 0;
        if (!pool_free(pool, (uintptr_t)frame)) success = false;
    }
    return success;
}

static uint64_t activate_task_image(const TaskImage *image, uint64_t kernel_cr3) {
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if (cr4 & CR4_PGE) {
        const uint64_t no_global = cr4 & ~(uint64_t)CR4_PGE;
        __asm__ volatile("mov %0, %%cr4" : : "r"(no_global) : "memory");
    }
    door_user_gate_arm(true);
    write_cr3((uintptr_t)image->frames[ROOT] | (kernel_cr3 & CR3_CACHE_BITS));
    return cr4;
}

static void deactivate_task_image(uint64_t kernel_cr3, uint64_t cr4) {
    write_cr3(kernel_cr3);
    door_user_gate_arm(false);
    if (cr4 & CR4_PGE)
        __asm__ volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
}

unsigned door_run_isolated_user_probe(PagePool *pool, bool fault_image,
                                       DoorUserFault *fault) {
    TaskImage image;
    image.allocated = 0;
    unsigned result = DOOR_PROBE_FAILED;
    if (!fault || !enable_nx() || !legacy_fx_ready()) return result;
    const uint64_t kernel_cr3 = read_cr3();
    if (prepare_task_image(&image, pool, kernel_cr3,
                           fault_image ? door_user_fault_blob : door_user_blob,
                           fault_image ? door_user_fault_blob_end : door_user_blob_end)) {
        door_user_syscall_count = 0;
        const uint64_t cr4 = activate_task_image(&image, kernel_cr3);
        result = door_enter_user_probe(DOOR_USER_TEXT, DOOR_USER_STACK_TOP);
        deactivate_task_image(kernel_cr3, cr4);
        if (result == DOOR_PROBE_OK && door_user_syscall_count != 3)
            result = DOOR_PROBE_FAILED;
        if (result == DOOR_PROBE_FAULT) {
            fault->vector = door_user_fault.vector;
            fault->error = door_user_fault.error;
            fault->rip = door_user_fault.rip;
            fault->address = door_user_fault.address;
        }
    }
    return release_task_image(&image, pool) ? result : DOOR_PROBE_FAILED;
}

/* GPR order matches the assembly stack after the interrupt prologue. */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t rip, cs, rflags, rsp, ss;
    unsigned char fx[512];
} UserContext;

_Static_assert(offsetof(UserContext, fx) == DOOR_CONTEXT_FX_OFFSET &&
               DOOR_CONTEXT_QWORDS * sizeof(uint64_t) == DOOR_CONTEXT_FX_OFFSET &&
               offsetof(UserContext, rdi) == 64 && offsetof(UserContext, rip) == 120 &&
               sizeof(UserContext) % 16 == 0, "assembly user context");
_Alignas(16) static UserContext scheduled_context[2];
UserContext *volatile door_active_context;
volatile uint32_t door_schedule_reason;
extern const unsigned char door_sched_blob[], door_sched_blob_end[];
extern const unsigned char door_sched_fault_blob[], door_sched_fault_blob_end[];
extern unsigned door_enter_scheduled_user(UserContext *context);

static void init_user_context(UserContext *context, uint64_t seed) {
    volatile unsigned char *bytes = (volatile unsigned char *)context;
    for (size_t i = 0; i < sizeof *context; ++i) bytes[i] = 0;
    context->rdi = seed;
    context->rip = DOOR_USER_TEXT;
    context->cs = DOOR_USER_CODE;
    context->rflags = 2; /* No active IRQs; this test is cooperative. */
    context->rsp = DOOR_USER_STACK_TOP;
    context->ss = DOOR_USER_DATA;
    for (unsigned i = 0; i < sizeof context->fx; ++i)
        context->fx[i] = door_clean_fx[i];
}



extern const unsigned char door_preempt_blob[], door_preempt_blob_end[];
extern const unsigned char door_preempt_spin[], door_preempt_spin_end[];
enum { USER_IF = 1 << 9 };

static unsigned dispatch_task(TaskImage *image, UserContext *context,
                              uint64_t kernel_cr3, bool timed, DoorTaskSource source,
                              uint64_t *journal_id) {
    door_active_context = context;
    const uint64_t cr4 = activate_task_image(image, kernel_cr3);
    unsigned result = DOOR_PROBE_FAILED;
    const bool ready = !timed || door_timer_begin_slice();
    if (ready && journal_id) *journal_id = door_task_begin(source);
    if (ready && (!journal_id || *journal_id)) result = door_enter_scheduled_user(context);
    if (timed) door_timer_end_slice();
    deactivate_task_image(kernel_cr3, cr4);
    door_active_context = 0;
    return result;
}

#ifdef DOOR_VM_USER_FILE
/* Entry 2 remains absent: a guard page separates the stack from RW/NX data. */
_Static_assert(DOOR_USER_DATA_ADDR == DOOR_USER_TEXT + 3 * DOOR_PAGE_SIZE, "data slot");

static bool map_app_data(TaskImage *image, PagePool *pool, const DoorApp *app) {
    if (!(app->data_size || app->bss_size)) return true;
    if (app->data_size > DOOR_PAGE_SIZE ||
        app->bss_size > DOOR_PAGE_SIZE - app->data_size) return false;
    const uintptr_t phys = pool_alloc(pool);
    if (!phys) return false;
    image->frames[DATA_FRAME] = (volatile uint64_t *)phys;
    ++image->allocated;
    volatile unsigned char *bytes = (volatile unsigned char *)phys;
    for (size_t i = 0; i < DOOR_PAGE_SIZE; ++i)
        bytes[i] = i < app->data_size ? app->data[i] : 0;
    image->frames[TABLE][3] = entry(image->frames[DATA_FRAME]) | PAGE_USER | PAGE_NX;
    return true;
}

extern const unsigned char door_win_exit_blob[], door_win_exit_blob_end[];
extern const unsigned char door_win_stdout_blob[], door_win_write_blob[], door_win_command_blob[];
extern const unsigned char door_win_heap_validate[], door_win_heap_compact[];
extern const unsigned char door_win_process_heap[], door_win_alloc[], door_win_free[], door_win_heap_size[];
extern const unsigned char door_win_realloc[];
extern const unsigned char door_win_get_error[], door_win_set_error[];
extern const unsigned char door_win_file_type[], door_win_console_mode[], door_win_write_wide[];
extern const unsigned char door_win_current_process[], door_win_current_process_id[];
extern const unsigned char door_win_exit_code_process[];
extern const unsigned char door_win_current_thread[], door_win_current_thread_id[], door_win_startup[];
extern const unsigned char door_win_system_info[], door_win_codepage[], door_win_cpinfo[], door_win_mb_to_wide[];
extern const unsigned char door_win_wide_to_mb[], door_win_command_a[];
extern const unsigned char door_win_env_get[], door_win_env_free[];
extern const unsigned char door_win_cwd_w[], door_win_module_path_w[], door_win_file_attr_w[];
extern const unsigned char door_win_module_handle_w[], door_win_is_valid_codepage[];
extern const unsigned char door_win_file_attr_ex_w[], door_win_file_open[], door_win_file_close[], door_win_file_read[];
extern const unsigned char door_win_file_size[], door_win_file_seek[], door_win_file_time[], door_win_full_path_w[];
extern const unsigned char door_win_module_handle_ex_w[];
extern const unsigned char door_win_file_apis_ansi[], door_win_is_thread_fiber[];
extern const unsigned char door_win_user_lcid[], door_win_locale_info_w[], door_win_is_valid_locale[];
extern const unsigned char door_win_time_zone_info[], door_win_utc_to_local[], door_win_date_format_w[];
extern const unsigned char door_win_time_format_w[];
extern const unsigned char door_win_processor_feature[];
extern const unsigned char door_win_filetime_to_system[], door_win_system_to_filetime[], door_win_compare_file_time[];
extern const unsigned char door_win_file_size_legacy[], door_win_file_info[], door_win_file_identity[];
extern const unsigned char door_win_find_first[], door_win_find_first_ex[], door_win_find_next[], door_win_find_close[];
extern const unsigned char door_win_drive_type[], door_win_drives[], door_win_drive_strings[];
enum {
    PE_GLUE_SLOT = (DOOR_USER_PE_GLUE - DOOR_USER_TEXT) / DOOR_PAGE_SIZE,
    PE_ARGS_SLOT = (DOOR_USER_PE_ARGS - DOOR_USER_TEXT) / DOOR_PAGE_SIZE,
    PE_HEAP_SLOT = (DOOR_USER_PE_HEAP - DOOR_USER_TEXT) / DOOR_PAGE_SIZE,
    PE_STACK_SLOT = (DOOR_USER_PE_STACK_TOP - DOOR_USER_TEXT) / DOOR_PAGE_SIZE - 1
};
_Static_assert(PE_GLUE_SLOT > (2 * DOOR_PE_LAB_STRIDE + DOOR_PE_LAB_DATA_BYTES) / DOOR_PAGE_SIZE &&
               PE_GLUE_SLOT + 2 == PE_ARGS_SLOT && PE_ARGS_SLOT < PE_HEAP_SLOT &&
               PE_HEAP_SLOT < PE_STACK_SLOT - 1 &&
               PE_STACK_SLOT < TASK_LEAF_LIMIT * TABLE_ENTRIES - 1,
               "PE sections, glue and stack must have distinct ranges");
_Static_assert(DOOR_WIN_HEAP_BLOCK == (1u << DOOR_WIN_HEAP_BLOCK_SHIFT) &&
               DOOR_WIN_HEAP_BLOCK * 16 == DOOR_PAGE_SIZE && (DOOR_WIN_HEAP_MASK + 1) == (1u << 15),
               "lab heap must fit one page");
_Static_assert(DOOR_WIN_HEAP_MASK == (1u << DOOR_WIN_HEAP_SLOTS)-1 &&
               DOOR_WIN_HEAP_SIZES >= DOOR_WIN_FILE_PATH_OFFSET +
                   DOOR_WIN_FILE_PATH_UNITS * sizeof(uint16_t) &&
               DOOR_WIN_HEAP_SIZES + DOOR_WIN_HEAP_SLOTS * sizeof(uint16_t) <= DOOR_WIN_HEAP_BLOCK,
               "heap sizes must fit after file scratch storage");
_Static_assert(DOOR_USER_PE_LASTERR >= DOOR_USER_PE_HEAP + sizeof(uint32_t) &&
               DOOR_USER_PE_LASTERR + sizeof(uint32_t) <= DOOR_USER_PE_HEAP + DOOR_WIN_HEAP_BLOCK,
               "last error must not overlap the heap bitmap or blocks");
_Static_assert(DOOR_WIN_LINE_A_OFFSET >= DOOR_WIN_LINE_UNITS * sizeof(uint16_t) &&
               DOOR_WIN_LINE_A_OFFSET + DOOR_WIN_LINE_UNITS <= DOOR_PAGE_SIZE,
               "both command lines fit without overlap");
_Static_assert(DOOR_WIN_MODULE_OFFSET % sizeof(uint16_t) == 0 &&
               DOOR_WIN_MODULE_OFFSET >= DOOR_WIN_LINE_A_OFFSET + DOOR_WIN_LINE_UNITS &&
               DOOR_WIN_MODULE_OFFSET + sizeof(uint16_t) *
                   (1 + DOOR_WIN_ROOT_UNITS + DOOR_WIN_LINE_UNITS) <= DOOR_WIN_IMAGE_BASE_OFFSET &&
               DOOR_WIN_IMAGE_BASE_OFFSET % sizeof(uint64_t) == 0 &&
               DOOR_WIN_IMAGE_BASE_OFFSET + sizeof(uint64_t) <= DOOR_PAGE_SIZE,
               "process module path and its base fit in the read-only arguments page");
_Static_assert(DOOR_WIN_ENV_BLOCKS > 0 && DOOR_WIN_ENV_BLOCKS < 32 &&
               DOOR_WIN_ENV_BYTES == 2 * sizeof(uint16_t) &&
               DOOR_USER_PE_ENV_MASK >= DOOR_USER_PE_LASTERR + sizeof(uint32_t) &&
               DOOR_USER_PE_ENV >= DOOR_USER_PE_ENV_MASK + sizeof(uint32_t) &&
               DOOR_USER_PE_ENV + DOOR_WIN_ENV_BLOCKS * DOOR_WIN_ENV_BYTES <=
                   DOOR_USER_PE_HEAP + DOOR_WIN_HEAP_BLOCK,
               "private environment slots must not overlap metadata or user heap blocks");
_Static_assert(DOOR_WIN_FILE_PATH_OFFSET % sizeof(uint32_t) == 0 &&
               DOOR_WIN_FILE_META_BYTES == 9 * sizeof(uint32_t) &&
               DOOR_WIN_FILE_READ_BYTES <= DOOR_WIN_FILE_PATH_UNITS * sizeof(uint16_t) &&
               DOOR_WIN_FIND_STAGE_BYTES <= DOOR_WIN_FILE_PATH_UNITS * sizeof(uint16_t) &&
               44 + 13 * sizeof(uint16_t) <= DOOR_WIN_FIND_STAGE_BYTES &&
               DOOR_WIN_FILE_META_BYTES <= DOOR_WIN_FILE_PATH_UNITS * sizeof(uint16_t) &&
               DOOR_USER_PE_FILE_PATH >= DOOR_USER_PE_ENV + DOOR_WIN_ENV_BLOCKS * DOOR_WIN_ENV_BYTES &&
               DOOR_WIN_FILE_PATH_OFFSET + DOOR_WIN_FILE_PATH_UNITS * sizeof(uint16_t) <= DOOR_WIN_HEAP_BLOCK,
               "file mailbox must fit in the private heap metadata block");

/* Resolve a leaf table inside the task's private directory. It is not shared
 * with boot paging or with another task, and joins ordinary frame cleanup. */
static volatile uint64_t *task_leaf(TaskImage *image, PagePool *pool, unsigned slot) {
    const unsigned directory = slot / TABLE_ENTRIES;
    if (directory >= TASK_LEAF_LIMIT) return NULL;
    volatile uint64_t *dir = image->frames[DIRECTORY];
    const uint64_t existing = dir[directory];
    if (existing & PAGE_PRESENT) {
        if ((existing & (PAGE_USER | PAGE_LARGE)) != PAGE_USER) return NULL;
        return (volatile uint64_t *)(uintptr_t)(existing & PHYSICAL_FRAME_MASK);
    }
    if (!pool || image->allocated >= FRAME_CAPACITY) return NULL;
    const uintptr_t phys = pool_alloc(pool);
    if (!phys) return NULL;
    volatile uint64_t *leaf = (volatile uint64_t *)phys;
    image->frames[image->allocated++] = leaf;
    for (unsigned i = 0; i < TABLE_ENTRIES; ++i) leaf[i] = 0;
    dir[directory] = entry(leaf) | PAGE_USER;
    return leaf;
}

/* The task page table is inactive until all validation and fixups complete. */
static bool map_pe_pages(TaskImage *image, PagePool *pool, unsigned slot,
                         const unsigned char *source, size_t init, size_t extent,
                         uint64_t flags, unsigned *first) {
    if (!extent || extent > FRAME_CAPACITY * DOOR_PAGE_SIZE ||
        init > extent || (init && !source) || ((flags & PAGE_WRITE) && !(flags & PAGE_NX)))
        return false;
    const unsigned pages = (extent + DOOR_PAGE_SIZE - 1u) / DOOR_PAGE_SIZE;
    if (slot >= PE_STACK_SLOT - 1 || pages > PE_STACK_SLOT - 1 - slot) return false;
    /* Allocate needed tables before data frames so fixups index only data. */
    for (unsigned page = 0; page < pages; ++page) {
        volatile uint64_t *leaf = task_leaf(image, pool, slot + page);
        if (!leaf || (leaf[(slot + page) % TABLE_ENTRIES] & PAGE_PRESENT)) return false;
    }
    if (pages > FRAME_CAPACITY - image->allocated) return false;
    *first = image->allocated;
    for (unsigned page = 0; page < pages; ++page) {
        volatile uint64_t *leaf = task_leaf(image, NULL, slot + page);
        if (!leaf) return false;
        const uintptr_t phys = pool_alloc(pool);
        if (!phys) return false;
        image->frames[image->allocated++] = (volatile uint64_t *)phys;
        volatile unsigned char *bytes = (volatile unsigned char *)phys;
        const size_t start = page * DOOR_PAGE_SIZE;
        for (size_t i = 0; i < DOOR_PAGE_SIZE; ++i)
            bytes[i] = start + i < init ? source[start + i] : 0;
        leaf[(slot + page) % TABLE_ENTRIES] = phys | PAGE_PRESENT | PAGE_USER | flags;
    }
    return true;
}

static bool patch_pe_iat(TaskImage *image, unsigned first, size_t offset, uint64_t value) {
    const unsigned slot = first + offset / DOOR_PAGE_SIZE;
    volatile uint64_t *leaf = task_leaf(image, NULL, slot);
    if (!leaf || (offset & 7u)) return false;
    const uint64_t mapping = leaf[slot % TABLE_ENTRIES];
    const uint64_t rights = PAGE_PRESENT | PAGE_USER | PAGE_NX;
    if ((mapping & (rights | PAGE_WRITE)) != rights) return false;
    const uintptr_t phys = mapping & PHYSICAL_FRAME_MASK;
    volatile uint64_t *p = (volatile uint64_t *)(phys + offset % DOOR_PAGE_SIZE);
    *p = value;
    return true;
}

typedef struct { unsigned slot, mapped; } PePageRun;

/* Track large section runs by virtual slots instead of growing TaskImage or the
 * kernel stack with a frame pointer for every BSS page. */
static bool release_pe_run(TaskImage *image, PagePool *pool, PePageRun *run) {
    bool ok = true;
    while (run->mapped) {
        const unsigned slot = run->slot + --run->mapped;
        volatile uint64_t *leaf = task_leaf(image, NULL, slot);
        if (!leaf || !(leaf[slot % TABLE_ENTRIES] & PAGE_PRESENT)) {
            ok = false;
            continue;
        }
        const uintptr_t frame = leaf[slot % TABLE_ENTRIES] & PHYSICAL_FRAME_MASK;
        leaf[slot % TABLE_ENTRIES] = 0;
        volatile uint64_t *page = (volatile uint64_t *)frame;
        for (unsigned i = 0; i < TABLE_ENTRIES; ++i) page[i] = 0;
        if (!pool_free(pool, frame)) ok = false;
    }
    return ok;
}

typedef struct { TaskImage *image; } DataFixup;

static bool apply_pe_data_fixup(void *ctx, uint32_t offset, uint32_t rva, bool readonly) {
    const DataFixup *run = ctx;
    if ((offset & 7u) || offset < DOOR_PE_STANDARD_STRIDE) return false;
    const unsigned slot = offset / DOOR_PAGE_SIZE;
    volatile uint64_t *leaf = task_leaf(run->image, NULL, slot);
    if (!leaf) return false;
    const uint64_t entry = leaf[slot % TABLE_ENTRIES];
    const uint64_t mask = PAGE_PRESENT | PAGE_USER | PAGE_WRITE | PAGE_NX;
    const uint64_t required = mask & ~(readonly ? PAGE_WRITE : 0);
    if ((entry & mask) != required) return false;
    const uintptr_t phys = entry & PHYSICAL_FRAME_MASK;
    volatile uint64_t *dest = (volatile uint64_t *)(phys + offset % DOOR_PAGE_SIZE);
    *dest = DOOR_USER_TEXT + rva;
    return true;
}

static bool map_pe_data(TaskImage *image, PagePool *pool, const DoorPeLab *pe,
                         unsigned code, PePageRun *run) {
    if (!pe->data_size) return !pe->data_init;
    if (pe->data_size > DOOR_PE_LAB_DATA_BYTES || pe->data_init > pe->data_size ||
        (pe->data_init && (!pe->reader || pe->data_offset > UINT32_MAX - pe->data_init)) ||
        pe->data_rva < pe->section_alignment ||
        pe->data_rva % DOOR_PAGE_SIZE) return false;
    const unsigned start = code + (pe->data_rva - pe->section_alignment) / DOOR_PAGE_SIZE;
    const unsigned pages = (pe->data_size + DOOR_PAGE_SIZE - 1u) / DOOR_PAGE_SIZE;
    if (start >= PE_GLUE_SLOT - 1 || pages > PE_GLUE_SLOT - 1 - start) return false;
    run->slot = start;
    for (unsigned p = 0; p < pages; ++p) {
        const unsigned slot = start + p;
        volatile uint64_t *leaf = task_leaf(image, pool, slot);
        if (!leaf || (leaf[slot % TABLE_ENTRIES] & PAGE_PRESENT)) return false;
        const uintptr_t phys = pool_alloc(pool);
        if (!phys) return false;
        volatile uint64_t *words = (volatile uint64_t *)phys;
        for (unsigned i = 0; i < TABLE_ENTRIES; ++i) words[i] = 0;
        leaf[slot % TABLE_ENTRIES] = phys | PAGE_PRESENT | PAGE_USER | PAGE_WRITE | PAGE_NX;
        ++run->mapped;
        const uint32_t from = p * DOOR_PAGE_SIZE;
        if (from < pe->data_init) {
            const size_t remaining = pe->data_init - from;
            const size_t chunk = remaining < DOOR_PAGE_SIZE ? remaining : DOOR_PAGE_SIZE;
            if (pe->reader(pe->read_ctx, pe->data_offset + from,
                           (unsigned char *)phys, chunk) != DOOR_PE_OK) return false;
        }
    }
    return true;
}

/* Stream one physical frame at a time into the inactive table. Record
 * every page before I/O so partial reads follow the same cleanup path. */
static bool map_pe_file_run(TaskImage *image, PagePool *pool, const DoorPeLab *pe,
                            unsigned slot_base, unsigned skip, uint32_t file_offset,
                            size_t size, uint64_t flags, PePageRun *run) {
    if (!pe->reader || !size || size > DOOR_PE_LAB_FILE_MAX ||
        file_offset > UINT32_MAX - size) return false;
    const unsigned pages = (size + DOOR_PAGE_SIZE - 1u) / DOOR_PAGE_SIZE;
    if (slot_base >= PE_GLUE_SLOT - 1 || pages > PE_GLUE_SLOT - 1 - slot_base ||
        skip > pages) return false;
    run->slot = slot_base + skip;
    for (unsigned i = skip; i < pages; ++i) {
        const unsigned slot = slot_base + i;
        volatile uint64_t *leaf = task_leaf(image, pool, slot);
        if (!leaf || (leaf[slot % TABLE_ENTRIES] & PAGE_PRESENT)) return false;
        const uintptr_t phys = pool_alloc(pool);
        if (!phys) return false;
        volatile uint64_t *words = (volatile uint64_t *)phys;
        for (unsigned j = 0; j < TABLE_ENTRIES; ++j) words[j] = 0;
        leaf[slot % TABLE_ENTRIES] = phys | PAGE_PRESENT | PAGE_USER | flags;
        ++run->mapped;
        const uint32_t start = i * DOOR_PAGE_SIZE;
        const size_t remaining = size - start;
        const size_t chunk = remaining < DOOR_PAGE_SIZE ? remaining : DOOR_PAGE_SIZE;
        if (pe->reader(pe->read_ctx, file_offset + start,
                       (unsigned char *)phys, chunk) != DOOR_PE_OK) return false;
    }
    return true;
}

static bool bind_pe_imports(TaskImage *image, PagePool *pool, const DoorPeLab *pe,
                            const uint16_t *line, size_t units, unsigned *code_slot, PePageRun *run,
                            PePageRun *text_run, PePageRun *ro_run, PePageRun *meta_run, PePageRun *import_run,
                            PePageRun *resource_run, volatile uint16_t **mailbox, unsigned *modes) {
    const bool compact = pe->section_alignment == DOOR_PE_STANDARD_STRIDE;
    if (!compact && pe->section_alignment != DOOR_PE_LAB_STRIDE) return false;
    const unsigned code = compact ? 1 : 0;
    const size_t len = (uintptr_t)door_win_exit_blob_end - (uintptr_t)door_win_exit_blob;
    static const unsigned char *const targets[DOOR_WIN_API_COUNT] = {
        [DOOR_WIN_EXIT] = door_win_exit_blob,
        [DOOR_WIN_STDOUT] = door_win_stdout_blob,
        [DOOR_WIN_WRITE] = door_win_write_blob,
        [DOOR_WIN_COMMAND] = door_win_command_blob,
        [DOOR_WIN_PROCESS_HEAP] = door_win_process_heap,
        [DOOR_WIN_ALLOC] = door_win_alloc,
        [DOOR_WIN_FREE] = door_win_free,
        [DOOR_WIN_HEAP_SIZE] = door_win_heap_size,
        [DOOR_WIN_HEAP_REALLOC] = door_win_realloc,
        [DOOR_WIN_HEAP_COMPACT] = door_win_heap_compact,
        [DOOR_WIN_HEAP_VALIDATE] = door_win_heap_validate,
        [DOOR_WIN_GET_ERROR] = door_win_get_error,
        [DOOR_WIN_SET_ERROR] = door_win_set_error,
        [DOOR_WIN_FILE_TYPE] = door_win_file_type,
        [DOOR_WIN_CONSOLE_MODE] = door_win_console_mode,
        [DOOR_WIN_WRITE_WIDE] = door_win_write_wide,
        [DOOR_WIN_PROCESS] = door_win_current_process,
        [DOOR_WIN_PROCESS_ID] = door_win_current_process_id,
        [DOOR_WIN_EXIT_CODE_PROCESS] = door_win_exit_code_process,
        [DOOR_WIN_THREAD] = door_win_current_thread,
        [DOOR_WIN_THREAD_ID] = door_win_current_thread_id,
        [DOOR_WIN_STARTUP] = door_win_startup,
        [DOOR_WIN_SYSTEM_INFO] = door_win_system_info,
        [DOOR_WIN_ACP] = door_win_codepage,
        [DOOR_WIN_OEMCP] = door_win_codepage,
        [DOOR_WIN_CONSOLE_OUTPUT_CP] = door_win_codepage,
        [DOOR_WIN_IS_VALID_CODEPAGE] = door_win_is_valid_codepage,
        [DOOR_WIN_CPINFO] = door_win_cpinfo,
        [DOOR_WIN_MB_TO_WIDE] = door_win_mb_to_wide,
        [DOOR_WIN_WIDE_TO_MB] = door_win_wide_to_mb,
        [DOOR_WIN_COMMAND_A] = door_win_command_a,
        [DOOR_WIN_ENV_GET] = door_win_env_get,
        [DOOR_WIN_ENV_FREE] = door_win_env_free,
        [DOOR_WIN_CWD_W] = door_win_cwd_w,
        [DOOR_WIN_MODULE_PATH_W] = door_win_module_path_w,
        [DOOR_WIN_MODULE_HANDLE_W] = door_win_module_handle_w,
        [DOOR_WIN_MODULE_HANDLE_EX_W] = door_win_module_handle_ex_w,
        [DOOR_WIN_FILE_ATTR_W] = door_win_file_attr_w,
        [DOOR_WIN_FILE_ATTR_EX_W] = door_win_file_attr_ex_w,
        [DOOR_WIN_FILE_OPEN] = door_win_file_open,
        [DOOR_WIN_FILE_CLOSE] = door_win_file_close,
        [DOOR_WIN_FILE_READ] = door_win_file_read,
        [DOOR_WIN_FILE_SIZE] = door_win_file_size,
        [DOOR_WIN_FILE_SEEK] = door_win_file_seek,
        [DOOR_WIN_FILE_TIME] = door_win_file_time,
        [DOOR_WIN_FULL_PATH_W] = door_win_full_path_w,
        [DOOR_WIN_FILE_SIZE_LEGACY] = door_win_file_size_legacy,
        [DOOR_WIN_FILE_INFO] = door_win_file_info,
        [DOOR_WIN_FILE_IDENTITY] = door_win_file_identity,
        [DOOR_WIN_DRIVE_TYPE] = door_win_drive_type,
        [DOOR_WIN_DRIVES] = door_win_drives,
        [DOOR_WIN_DRIVE_STRINGS] = door_win_drive_strings,
        [DOOR_WIN_FIND_FIRST] = door_win_find_first,
        [DOOR_WIN_FIND_FIRST_EX] = door_win_find_first_ex,
        [DOOR_WIN_FIND_NEXT] = door_win_find_next,
        [DOOR_WIN_FIND_CLOSE] = door_win_find_close,
        [DOOR_WIN_FILETIME_TO_SYSTEM] = door_win_filetime_to_system,
        [DOOR_WIN_SYSTEM_TO_FILETIME] = door_win_system_to_filetime,
        [DOOR_WIN_COMPARE_FILE_TIME] = door_win_compare_file_time,
        [DOOR_WIN_FILE_APIS_ANSI] = door_win_file_apis_ansi,
        [DOOR_WIN_IS_THREAD_FIBER] = door_win_is_thread_fiber,
        [DOOR_WIN_USER_LCID] = door_win_user_lcid,
        [DOOR_WIN_LOCALE_INFO_W] = door_win_locale_info_w,
        [DOOR_WIN_IS_VALID_LOCALE] = door_win_is_valid_locale,
        [DOOR_WIN_TIME_ZONE_INFO] = door_win_time_zone_info,
        [DOOR_WIN_UTC_TO_LOCAL] = door_win_utc_to_local,
        [DOOR_WIN_DATE_FORMAT_W] = door_win_date_format_w,
        [DOOR_WIN_TIME_FORMAT_W] = door_win_time_format_w,
        [DOOR_WIN_PROCESSOR_FEATURE] = door_win_processor_feature
    };
    const size_t imports_size = pe->idata_size ? pe->idata_size : pe->rdata_size;
    if (!line || units < 2 || line[0] == ' ' || units > DOOR_WIN_LINE_UNITS || line[units - 1] != 0 ||
        !pe->rdata_size || pe->rdata_size > DOOR_PE_LAB_RDATA_BYTES ||
        pe->rdata_rva <= pe->section_alignment || pe->rdata_rva % DOOR_PAGE_SIZE ||
        !pe->import_count || pe->import_count > DOOR_WIN_API_COUNT ||
        (pe->iat_offset & 7u) || pe->iat_offset > imports_size ||
        8 * pe->import_count > imports_size - pe->iat_offset ||
        pe->size > DOOR_PE_LAB_TEXT_BYTES || !len || len > (PE_ARGS_SLOT - PE_GLUE_SLOT) * DOOR_PAGE_SIZE)
        return false;
    /* The launch console accepts printable ASCII only, a byte-for-byte UTF-8 subset. */
    for (size_t i = 0; i + 1 < units; ++i)
        if (line[i] < 32 || line[i] > 126) return false;
    volatile uint64_t *table = image->frames[TABLE];
    volatile uint64_t *stack_leaf = task_leaf(image, pool, PE_STACK_SLOT);
    const unsigned stack_index = PE_STACK_SLOT % TABLE_ENTRIES;
    if (!stack_leaf || (stack_leaf[stack_index] & PAGE_PRESENT)) return false;
    stack_leaf[stack_index] = table[1];
    table[1] = 0;
    if (compact) {
        table[1] = table[0];
        table[0] = 0;
    }
    unsigned first;
    if (!map_pe_file_run(image, pool, pe, code, 1, pe->code_offset, pe->size, 0,
                         text_run)) return false;
    /* At most two RX pages, ending before the separate NX argument page. */
    if (!map_pe_pages(image, pool, PE_GLUE_SLOT, door_win_exit_blob, len, len, 0, &first))
        return false;
    const unsigned ro_slot = code + (pe->rdata_rva - pe->section_alignment) / DOOR_PAGE_SIZE;
    if (!map_pe_file_run(image, pool, pe, ro_slot, 0, pe->rdata_offset, pe->rdata_size,
                         PAGE_NX, ro_run)) return false;
    unsigned iat_slot = ro_slot;
    if (pe->idata_size) {
        if (!compact || pe->idata_size > DOOR_PE_LAB_IDATA_BYTES ||
            pe->idata_rva <= pe->rdata_rva || pe->idata_rva % DOOR_PAGE_SIZE) return false;
        iat_slot = code + (pe->idata_rva - pe->section_alignment) / DOOR_PAGE_SIZE;
        if (!map_pe_file_run(image, pool, pe, iat_slot, 0, pe->idata_offset, pe->idata_size,
                             PAGE_NX, import_run)) return false;
    }
    for (unsigned j = 0; j < pe->import_count; ++j) {
        const unsigned id = pe->imports[j];
        if (id >= DOOR_WIN_API_COUNT) return false;
        const size_t offset = (uintptr_t)targets[id] - (uintptr_t)door_win_exit_blob;
        if (offset >= len) return false;
        if (!patch_pe_iat(image, iat_slot, pe->iat_offset + j*8,
                          DOOR_USER_PE_GLUE + offset)) return false;
    }
    if (pe->pdata_size) {
        if (!compact || pe->pdata_size > DOOR_PE_LAB_PDATA_BYTES ||
            pe->pdata_rva <= pe->rdata_rva || pe->pdata_rva % DOOR_PAGE_SIZE) return false;
        const unsigned slot = code + (pe->pdata_rva - pe->section_alignment) / DOOR_PAGE_SIZE;
        if (!map_pe_file_run(image, pool, pe, slot, 0, pe->pdata_offset, pe->pdata_size,
                             PAGE_NX, meta_run)) return false;
    }
    if (pe->resource_size) {
        if (!compact || pe->resource_size > DOOR_PE_LAB_RSRC_BYTES ||
            pe->resource_rva <= pe->rdata_rva || pe->resource_rva % DOOR_PAGE_SIZE) return false;
        const unsigned slot = code + (pe->resource_rva - pe->section_alignment) / DOOR_PAGE_SIZE;
        if (!map_pe_file_run(image, pool, pe, slot, 0, pe->resource_offset, pe->resource_size,
                             PAGE_NX, resource_run)) return false;
    }
    *code_slot = code;
    DataFixup fixup = {image};
    if (!map_pe_data(image, pool, pe, code, run) ||
        (pe->reloc_size && (!compact || door_pe_lab_fixups(pe, apply_pe_data_fixup, &fixup) != DOOR_PE_OK)) ||
        !map_pe_pages(image, pool, PE_ARGS_SLOT, (const unsigned char *)line,
                      units * sizeof *line, DOOR_PAGE_SIZE, PAGE_NX, &first))
        return false;
    volatile unsigned char *const args = (volatile unsigned char *)image->frames[first];
    for (size_t i = 0; i < units; ++i) args[DOOR_WIN_LINE_A_OFFSET + i] = (unsigned char)line[i];
    /* The command prefix came from the same validated FAT path used to open the
     * image. Keep it separate from arguments so this query never returns them. */
    volatile uint16_t *const module = (volatile uint16_t *)(args + DOOR_WIN_MODULE_OFFSET);
    module[1] = DOOR_WIN_DRIVE;
    module[2] = DOOR_WIN_COLON;
    module[3] = DOOR_WIN_BACKSLASH;
    size_t path = 0;
    while (path + 1 < units && line[path] != ' ') {
        module[1 + DOOR_WIN_ROOT_UNITS + path] = line[path];
        ++path;
    }
    module[0] = (uint16_t)(DOOR_WIN_ROOT_UNITS + path);
    module[1 + DOOR_WIN_ROOT_UNITS + path] = 0;
    /* The image base is the RVA origin, not a promise of mapped PE headers. */
    volatile uint64_t *const image_base = (volatile uint64_t *)(args + DOOR_WIN_IMAGE_BASE_OFFSET);
    *image_base = DOOR_USER_TEXT + (uint64_t)code * DOOR_PAGE_SIZE - pe->section_alignment;
    /* These six pairs describe only the validated image sections, not the
     * glue, heap, stack, gaps or extra bytes in a rounded page. */
    _Static_assert(DOOR_WIN_IMAGE_RANGES_OFFSET + DOOR_WIN_IMAGE_RANGES_COUNT * 8 <= DOOR_PAGE_SIZE,
                  "Win64 section ranges fit in the read-only arguments page");
    volatile uint32_t *const ranges = (volatile uint32_t *)(args + DOOR_WIN_IMAGE_RANGES_OFFSET);
    ranges[0] = pe->section_alignment; ranges[1] = (uint32_t)pe->size;
    ranges[2] = pe->rdata_rva; ranges[3] = (uint32_t)pe->rdata_size;
    ranges[4] = pe->data_rva; ranges[5] = (uint32_t)pe->data_size;
    ranges[6] = pe->pdata_rva; ranges[7] = pe->pdata_size;
    ranges[8] = pe->idata_rva; ranges[9] = pe->idata_size;
    ranges[10] = pe->resource_rva; ranges[11] = pe->resource_size;
    if (!map_pe_pages(image, pool, PE_HEAP_SLOT, NULL, 0, DOOR_PAGE_SIZE,
                      PAGE_WRITE | PAGE_NX, &first)) return false;
    for (unsigned j = 0; j < pe->import_count; ++j) {
        if (pe->imports[j] == DOOR_WIN_FILE_ATTR_W) *modes |= 1u;
        if (pe->imports[j] == DOOR_WIN_FILE_ATTR_EX_W) *modes |= 2u;
        if (pe->imports[j] == DOOR_WIN_FILE_OPEN) *modes |= 4u;
        if (pe->imports[j] == DOOR_WIN_FILE_CLOSE) *modes |= 8u;
        if (pe->imports[j] == DOOR_WIN_FILE_READ) *modes |= 16u;
        if (pe->imports[j] == DOOR_WIN_FILE_SIZE ||
            pe->imports[j] == DOOR_WIN_FILE_SIZE_LEGACY) *modes |= 32u;
        if (pe->imports[j] == DOOR_WIN_FILE_SEEK) *modes |= 64u;
        if (pe->imports[j] == DOOR_WIN_FILE_TYPE) *modes |= 128u;
        if (pe->imports[j] == DOOR_WIN_FILE_TIME) *modes |= 256u;
        if (pe->imports[j] == DOOR_WIN_FILE_INFO) *modes |= (1u << 9) | (1u << 14);
        if (pe->imports[j] == DOOR_WIN_FILE_IDENTITY) *modes |= 1024u;
        if (pe->imports[j] == DOOR_WIN_FIND_FIRST ||
            pe->imports[j] == DOOR_WIN_FIND_FIRST_EX) *modes |= 1u << 11;
        if (pe->imports[j] == DOOR_WIN_FIND_NEXT) *modes |= 1u << 12;
        if (pe->imports[j] == DOOR_WIN_FIND_CLOSE) *modes |= 1u << 13;
    }
    if (*modes) {
        const uintptr_t frame = (uintptr_t)image->frames[first];
        *mailbox = (volatile uint16_t *)(frame + DOOR_WIN_FILE_PATH_OFFSET);
    }
    return true;
}

/* Shared only with the ring-3 scalar syscall stub on this single CPU. */
volatile uint8_t door_app_output_active;
volatile uint64_t door_app_exit_text, door_app_exit_top;
volatile uint32_t door_app_output_count;
volatile uint32_t door_app_exit_status;
volatile char door_app_output[DOOR_APP_OUTPUT_MAX];

/* Fixed, kernel-owned identity address; the syscall never accepts a user virtual
 * address or a sector number. Its capability is limited to the launch volume. */
static volatile uint16_t *stat_mailbox;
static const DoorFat16 *stat_volume;
static unsigned stat_calls, stat_modes, open_calls, read_calls, file_info_calls;
static uint32_t open_token, next_file_token;
static uint64_t open_cursor;
_Alignas(16) unsigned char door_stat_user_fx[512];
typedef struct { const DoorFat16 *source; unsigned budget; } WinStatIo;
/* One read-only file in the active lab task. No task can supply a C pointer. */
static WinStatIo open_io;
static DoorFat16 open_fs;
static DoorFatFile open_file;
/* Separate from file handles, with no path or sector provided by the host. */
static WinStatIo find_io;
static DoorFat16 find_fs;
static DoorFatSearch find_search;
static uint32_t find_token, next_find_token;
static unsigned find_calls;

static void close_lab_search(void) {
    find_token = 0;
    find_search.cursor.fs = NULL;
    find_fs.context = NULL;
    find_io.source = NULL;
}

static void close_lab_file(void) {
    open_token = 0;
    open_cursor = 0;
    open_file.fs = NULL;
    open_fs.context = NULL;
    open_io.source = NULL;
}

static bool stat_read_bounded(void *context, uint32_t lba, unsigned char *out) {
    WinStatIo *io = context;
    if (!io->budget) return false;
    --io->budget;
    return io->source->read(io->source->context, lba, out);
}

static bool leap_year(unsigned year) {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

/* FAT's local timestamps are interpreted as UTC for this lab volume. An absent
 * or invalid field stays zero rather than inventing seconds or a timezone. */
static uint64_t stat_filetime(uint16_t date, uint16_t time, unsigned fraction) {
    static const unsigned char month_days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    const unsigned year = 1980 + (date >> 9), month = (date >> 5) & 15u;
    const unsigned day = date & 31u, hour = time >> 11, minute = (time >> 5) & 63u;
    const unsigned second = (time & 31u) * 2;
    if (!month || month > 12 || !day || hour > 23 || minute > 59 ||
        second > 58 || fraction > 199 || day > month_days[month - 1] +
            (unsigned)(month == 2 && leap_year(year))) return 0;
    uint32_t days = 0;
    for (unsigned y = 1601; y < year; ++y) days += leap_year(y) ? 366u : 365u;
    for (unsigned m = 1; m < month; ++m) days += month_days[m - 1] + (m == 2 && leap_year(year));
    days += day - 1;
    return ((uint64_t)days * 86400 + hour * 3600 + minute * 60 + second) *
           UINT64_C(10000000) + fraction * UINT64_C(100000);
}

static void stat_store_time(volatile uint32_t *out, uint64_t ticks) {
    out[0] = (uint32_t)ticks;
    out[1] = (uint32_t)(ticks >> 32);
}

static void stat_store_times(volatile uint32_t *out, const DoorFatMeta *meta) {
    stat_store_time(out, stat_filetime(meta->created_date, meta->created_time, meta->created_fraction));
    stat_store_time(out + 2, stat_filetime(meta->accessed_date, 0, 0));
    stat_store_time(out + 4, stat_filetime(meta->modified_date, meta->modified_time, 0));
}

static DoorFatStatus lab_search_next(void) {
    DoorFatDirEntry item;
    const DoorFatStatus st = door_fat_search_next(&find_search, &item);
    if (st != DOOR_FAT_OK) return st;
    volatile uint32_t *const out = (volatile uint32_t *)stat_mailbox;
    for (unsigned i = 0; i < DOOR_WIN_FIND_STAGE_BYTES / 4; ++i) out[i] = 0;
    out[0] = item.meta.attributes ? item.meta.attributes : DOOR_WIN_NORMAL_ATTRIBUTE;
    stat_store_times(out + 1, &item.meta);
    out[8] = item.meta.size;
    volatile uint16_t *const name = stat_mailbox + DOOR_WIN_FIND_NAME_OFFSET / 2;
    for (unsigned i = 0; i < sizeof item.name && item.name[i]; ++i)
        name[i] = (unsigned char)item.name[i];
    return DOOR_FAT_OK;
}

uint32_t door_win_stat_dispatch(unsigned mode, uint64_t handle) {
    enum { FILE_NOT_FOUND = 2, PATH_NOT_FOUND = 3, ACCESS_DENIED = 5, INVALID_DRIVE = 15, READ_FAULT = 30,
           NOT_SUPPORTED = 50, INVALID_NAME = 123, BUSY = 170, FILE_CORRUPT = 1392,
           FILE_ATTRIBUTE_NORMAL = 0x80, NO_MORE_FILES = 18 };
    const uint32_t failure = UINT32_C(0x80000000);
    if (mode == 7) {
        if (!(stat_modes & 128u) || !open_token || handle != open_token)
            return failure | DOOR_WIN_ERROR_HANDLE;
        return DOOR_WIN_FILE_TYPE_DISK;
    }
    if (!stat_mailbox || !stat_volume || mode > 14 || !(stat_modes & (1u << mode)))
        return failure | NOT_SUPPORTED;
    if (mode == 13) {
        if (!find_token || handle != find_token) return failure | DOOR_WIN_ERROR_HANDLE;
        close_lab_search();
        return 1;
    }
    if (mode == 12) {
        if (!find_token || handle != find_token) return failure | DOOR_WIN_ERROR_HANDLE;
        if (find_calls >= 128) return failure | BUSY;
        ++find_calls;
        const DoorFatStatus st = lab_search_next();
        if (st == DOOR_FAT_OK) return 1;
        if (st == DOOR_FAT_MISSING) return failure | NO_MORE_FILES;
        return failure | (st == DOOR_FAT_IO || st == DOOR_FAT_TOO_BIG ? READ_FAULT : FILE_CORRUPT);
    }
    if (mode == 3) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        close_lab_file();
        return 1;
    }
    if (mode == 10) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        /* IDs are stable in this immutable volume. Empty files have slots too. */
        volatile uint32_t *out = (volatile uint32_t *)stat_mailbox;
        out[0] = open_file.meta.attributes ? open_file.meta.attributes : FILE_ATTRIBUTE_NORMAL;
        stat_store_times(out + 1, &open_file.meta);
        out[7] = open_fs.serial;
        out[8] = 0;
        out[9] = open_file.size;
        out[10] = 1;
        out[11] = (uint32_t)(open_file.file_id >> 32);
        out[12] = (uint32_t)open_file.file_id;
        return 0;
    }
    if (mode == 14) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        volatile uint32_t *out = (volatile uint32_t *)stat_mailbox;
        stat_store_times(out, &open_file.meta);
        /* FAT16 has no independent metadata-change timestamp. */
        stat_store_time(out + 6, 0);
        out[8] = open_file.meta.attributes ? open_file.meta.attributes : FILE_ATTRIBUTE_NORMAL;
        out[9] = 0;
        return 0;
    }
    if (mode == 9) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        if (file_info_calls >= 16) return failure | BUSY;
        ++file_info_calls;
        open_io.budget = 64;
        uint64_t bytes;
        const DoorFatStatus st = door_fat_allocation(&open_file, &bytes);
        if (st != DOOR_FAT_OK)
            return failure | (st == DOOR_FAT_IO || st == DOOR_FAT_TOO_BIG ? READ_FAULT : FILE_CORRUPT);
        /* FILE_STANDARD_INFO: signed 64-bit allocation and EOF, one FAT
           directory entry, no pending deletion, not a directory, zero pad. */
        volatile uint32_t *out = (volatile uint32_t *)stat_mailbox;
        stat_store_time(out, bytes);
        stat_store_time(out + 2, open_file.size);
        out[4] = 1;
        out[5] = 0;
        return 0;
    }
    if (mode == 8) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        stat_store_times((volatile uint32_t *)stat_mailbox, &open_file.meta);
        return 0;
    }
    if (mode == 5 || mode == 6) {
        enum { NEGATIVE_SEEK = 131 };
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        volatile uint32_t *slot = (volatile uint32_t *)stat_mailbox;
        uint64_t answer = open_file.size;
        if (mode == 6) {
            const unsigned origin = slot[2];
            if (origin > 2) return failure | DOOR_WIN_ERROR_PARAM;
            const uint64_t delta = (uint64_t)slot[1] << 32 | slot[0];
            const uint64_t max = UINT64_MAX >> 1;
            const uint64_t base = origin == 1 ? open_cursor : origin == 2 ? open_file.size : 0;
            /* FILE_BEGIN uses an unsigned delta. Signed relative deltas are
             * handled without ever negating INT64_MIN or overflowing. */
            if (origin != 0 && delta > max) {
                const uint64_t distance = ~delta + 1;
                if (distance > base) return failure | NEGATIVE_SEEK;
                answer = base - distance;
            } else {
                if (delta > max - base) return failure | DOOR_WIN_ERROR_PARAM;
                answer = base + delta;
            }
            open_cursor = answer;
        }
        slot[0] = (uint32_t)answer;
        slot[1] = (uint32_t)(answer >> 32);
        return 0;
    }
    if (mode == 4) {
        if (!open_token || handle != open_token) return failure | DOOR_WIN_ERROR_HANDLE;
        const uint32_t requested = *(volatile uint32_t *)stat_mailbox;
        if (requested > DOOR_WIN_FILE_READ_BYTES) return failure | DOOR_WIN_ERROR_PARAM;
        if (read_calls >= 32) return failure | BUSY;
        ++read_calls;
        if (open_cursor >= open_file.size) return 0;
        const uint32_t offset = (uint32_t)open_cursor;
        uint32_t count = open_file.size - offset;
        if (count > requested) count = requested;
        if (!count) return 0;
        unsigned char scratch[DOOR_WIN_FILE_READ_BYTES];
        open_io.budget = 64;
        const DoorFatStatus status = door_fat_read_at(&open_file, offset, scratch, count);
        if (status != DOOR_FAT_OK)
            return failure | (status == DOOR_FAT_IO ? READ_FAULT : FILE_CORRUPT);
        volatile unsigned char *dest = (volatile unsigned char *)stat_mailbox;
        for (uint32_t i = 0; i < count; ++i) dest[i] = scratch[i];
        open_cursor += count;
        return count;
    }
    if (mode == 2) {
        if (open_token || open_calls >= 16) return failure | BUSY;
        ++open_calls;
    } else if (mode == 11) {
        if (find_token || find_calls >= 128) return failure | BUSY;
        ++find_calls;
    } else {
        if (stat_calls >= 32) return failure | BUSY;
        ++stat_calls;
    }
    char path[DOOR_WIN_FILE_PATH_UNITS];
    unsigned len = 0;
    for (; len < sizeof path; ++len) {
        const uint16_t ch = stat_mailbox[len];
        if (!ch) break;
        if (ch < '!' || ch > '~') return failure | INVALID_NAME;
        path[len] = ch == '\\' ? '/' : (char)ch;
    }
    if (len == sizeof path) return failure | DOOR_WIN_ERROR_FILENAME_RANGE;
    if (!len) return failure | INVALID_NAME;
    path[len] = 0;
    char *name = path;
    if (len > 1 && path[1] == ':') {
        if (path[0] != 'D' && path[0] != 'd') return failure | INVALID_DRIVE;
        if (len < 3 || path[2] != '/') return failure | INVALID_NAME;
        name += 3;
    } else if (*name == '/') {
        ++name;
    }
    /* An absolute root is allowed. Reject UNC, doubled separators and dot
     * traversal; the FAT16 backend enforces its own short-name grammar. */
    if (*name == '/') return failure | INVALID_NAME;
    if (mode == 2 && !*name) return failure | ACCESS_DENIED;
    WinStatIo io = {stat_volume, 64};
    const DoorFat16 fs = {
        stat_read_bounded, &io, stat_volume->fat, stat_volume->root, stat_volume->data,
        stat_volume->clusters, stat_volume->root_entries, stat_volume->per_cluster, stat_volume->serial
    };
    DoorFatMeta meta;
    DoorFatStatus status;
    if (mode == 11) {
        if (next_find_token >= (UINT32_C(1) << DOOR_WIN_LAB_FILE_SHIFT) - 1) return failure | BUSY;
        find_io = (WinStatIo){stat_volume, 160};
        find_fs = fs;
        find_fs.context = &find_io;
        status = door_fat_search_open(&find_fs, name, &find_search);
        if (status == DOOR_FAT_MISSING) {
            close_lab_search();
            return failure | PATH_NOT_FOUND;
        }
        if (status == DOOR_FAT_OK) status = lab_search_next();
        if (status == DOOR_FAT_OK) {
            find_token = ((uint32_t)DOOR_WIN_FIND_PREFIX << DOOR_WIN_LAB_FILE_SHIFT) + ++next_find_token;
            return find_token;
        }
        close_lab_search();
    } else if (mode == 2) {
        open_io = io;
        open_fs = fs;
        open_fs.context = &open_io;
        status = door_fat_open(&open_fs, name, &open_file);
        if (status == DOOR_FAT_OK) {
            /* Never recycle a token during this boot, even across tasks. */
            if (next_file_token >= (UINT32_C(1) << DOOR_WIN_LAB_FILE_SHIFT) - 1) {
                close_lab_file();
                return failure | BUSY;
            }
            open_token = ((uint32_t)DOOR_WIN_LAB_FILE_PREFIX << DOOR_WIN_LAB_FILE_SHIFT) + ++next_file_token;
            return open_token;
        }
        close_lab_file();
    } else status = door_fat_stat(&fs, name, &meta);
    switch (status) {
    case DOOR_FAT_OK: {
        const uint32_t attributes = meta.attributes ? meta.attributes : FILE_ATTRIBUTE_NORMAL;
        if (mode) {
            /* Same fixed mailbox; the bounded path is already copied. These
             * are the nine DWORDs of WIN32_FILE_ATTRIBUTE_DATA, no padding. */
            volatile uint32_t *out = (volatile uint32_t *)stat_mailbox;
            out[0] = attributes;
            stat_store_times(out + 1, &meta);
            out[7] = 0;
            out[8] = meta.size;
        }
        return attributes;
    }
    case DOOR_FAT_MISSING: return failure | FILE_NOT_FOUND;
    case DOOR_FAT_NOT_DIR: return failure | PATH_NOT_FOUND;
    case DOOR_FAT_IS_DIR: return failure | ACCESS_DENIED;
    case DOOR_FAT_NAME: return failure | INVALID_NAME;
    case DOOR_FAT_IO: case DOOR_FAT_TOO_BIG: return failure | READ_FAULT;
    default: return failure | FILE_CORRUPT;
    }
}

unsigned door_run_user_file(PagePool *pool, const DoorApp *app, const DoorPeLab *pe,
                            const uint16_t *line, size_t units, const DoorFat16 *volume,
                            DoorAppOutput *output) {
    if (!output) return DOOR_PROBE_FAILED;
    output->count = 0;
    output->exit_status = 0;
    uint64_t journal_id = 0;
    unsigned prepared_pages = 0;
    const bool win = pe && pe->import_count;
    /* The Win64 namespace advertises only its already-mounted launch volume. */
    if (win && (!volume || !volume->read)) return DOOR_PROBE_FAILED;
    const size_t max_size = win ? DOOR_PE_LAB_TEXT_BYTES : DOOR_PAGE_SIZE;
    if (!app || !app->code || app->size > max_size || app->entry >= app->size ||
        !enable_nx() || !legacy_fx_ready()) return DOOR_PROBE_FAILED;
    TaskImage image;
    image.allocated = 0;
    _Alignas(16) UserContext context;
    unsigned result = DOOR_PROBE_FAILED;
    const uint64_t root = read_cr3();
    PagePoolSnapshot before;
    pool_snapshot(pool, &before);
    unsigned code_slot = 0;
    volatile uint16_t *mailbox = NULL;
    unsigned modes = 0;
    PePageRun run = {0}, text_run = {0}, ro_run = {0}, meta_run = {0}, import_run = {0}, resource_run = {0};
    const size_t first_page = app->size < DOOR_PAGE_SIZE ? app->size : DOOR_PAGE_SIZE;
    if (prepare_task_image(&image, pool, root, app->code, app->code + first_page) &&
        (win ? bind_pe_imports(&image, pool, pe, line, units, &code_slot, &run, &text_run, &ro_run, &meta_run, &import_run, &resource_run, &mailbox, &modes) :
               map_app_data(&image, pool, app))) {
        init_user_context(&context, 0);
        const uint64_t code = DOOR_USER_TEXT + code_slot * DOOR_PAGE_SIZE;
        const uint64_t top = win ? DOOR_USER_PE_STACK_TOP : DOOR_USER_STACK_TOP;
        context.rip = code + app->entry;
        /* Win64 function entry: dummy return address, then 32-byte home area. */
        context.rsp = win ? top - 40 : top;
        door_app_exit_text = win ? DOOR_USER_PE_GLUE : code;
        door_app_exit_top = top;
        context.rflags |= USER_IF;
        door_app_output_count = 0;
        door_app_exit_status = 0;
        door_app_output_active = 1;
        stat_volume = volume;
        stat_mailbox = mailbox;
        stat_modes = modes;
        stat_calls = open_calls = read_calls = file_info_calls = 0;
        close_lab_file();
        close_lab_search();
        find_calls = 0;
        /* Single serialized load: kernel pages already held before preparation
         * are excluded. This is a point sample, not peak or total RAM. */
        prepared_pages = pool_added_pages(pool, &before);
        result = dispatch_task(&image, &context, root, true,
                               pe ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB, &journal_id);
        close_lab_search();
        close_lab_file();
        stat_mailbox = NULL;
        stat_volume = NULL;
        stat_modes = 0;
        stat_calls = open_calls = read_calls = file_info_calls = 0;
        door_app_output_active = 0;
        door_app_exit_text = door_app_exit_top = 0;
    }
    const bool data_released = release_pe_run(&image, pool, &run);
    const bool text_released = release_pe_run(&image, pool, &text_run);
    const bool ro_released = release_pe_run(&image, pool, &ro_run);
    const bool meta_released = release_pe_run(&image, pool, &meta_run);
    const bool imports_released = release_pe_run(&image, pool, &import_run);
    const bool resources_released = release_pe_run(&image, pool, &resource_run);
    const bool cleanup_verified =
        release_task_image(&image, pool) && data_released && text_released &&
        ro_released && meta_released && imports_released && resources_released &&
        pool_unchanged(pool, &before);
    const unsigned observed = result;
    if (!cleanup_verified) result = DOOR_PROBE_FAILED;
    const uint32_t count = door_app_output_count;
    if (result == DOOR_PROBE_OK && count <= DOOR_APP_OUTPUT_MAX) {
        for (size_t i = 0; i < count; ++i) output->text[i] = door_app_output[i];
        output->count = count;
        output->exit_status = door_app_exit_status;
    }
    for (size_t i = 0; i < DOOR_APP_OUTPUT_MAX; ++i) door_app_output[i] = 0;
    door_app_output_count = 0;
    const uint32_t observed_exit_status = door_app_exit_status;
    door_app_exit_status = 0;
    if (journal_id) {
        DoorTaskOutcome outcome = DOOR_TASK_UNCONFIRMED;
        if (observed == DOOR_PROBE_OK && count <= DOOR_APP_OUTPUT_MAX) outcome = DOOR_TASK_EXITED;
        else if (observed == DOOR_PROBE_FAULT) outcome = DOOR_TASK_FAULTED;
        else if (observed == DOOR_PROBE_PREEMPTED) outcome = DOOR_TASK_TIMED_OUT;
        else if (observed == DOOR_PROBE_YIELDED) outcome = DOOR_TASK_YIELDED;
        if (!door_task_finish(journal_id, outcome, observed_exit_status, cleanup_verified, prepared_pages))
            return DOOR_PROBE_FAILED;
    }
    return result;
}
#endif

#ifdef DOOR_VM_USER_FILE
static bool test_app_data_pressure(PagePool *pool, uint64_t root, bool expect_data) {
    static const unsigned char initial[] = {0x25, 0x80, 0x71};
    static const DoorApp app = {.data = initial, .data_size = sizeof initial, .bss_size = 9};
    TaskImage image;
    image.allocated = 0;
    bool valid = false;
    volatile unsigned char *bytes = NULL;
    if (prepare_task_image(&image, pool, root, door_user_blob, door_user_blob_end)) {
        const bool mapped = map_app_data(&image, pool, &app);
        valid = mapped == expect_data && image.frames[TABLE][2] == 0;
        if (mapped) {
            bytes = (volatile unsigned char *)image.frames[DATA_FRAME];
            valid = valid && image.allocated == FRAME_COUNT + 1 &&
                image.frames[TABLE][3] == (entry(image.frames[DATA_FRAME]) | PAGE_USER | PAGE_NX);
            for (unsigned i = 0; i < DOOR_PAGE_SIZE; ++i)
                if (bytes[i] != (i < sizeof initial ? initial[i] : 0)) valid = false;
        } else {
            valid = valid && image.allocated == FRAME_COUNT && image.frames[TABLE][3] == 0;
        }
    }
    if (!release_task_image(&image, pool)) return false;
    if (bytes) {
        /* The backing page is still reserved to this pool; this serial test
         * has no concurrent allocator, so check it before the next claim. */
        for (unsigned i = 0; i < DOOR_PAGE_SIZE; ++i)
            if (bytes[i]) return false;
    }
    return valid;
}

enum { TEST_PE_SLOT = 16, TEST_PE_TAIL = 17, TEST_PE_SHORT_READ = 5 };
typedef struct { bool fail_read; unsigned reads; } PeReadFixture;
static DoorPeStatus read_test_pe_section(void *context, uint32_t offset,
                                         unsigned char *out, size_t bytes) {
    PeReadFixture *fixture = context;
    if (!((offset == 0 && bytes == DOOR_PAGE_SIZE) ||
          (offset == DOOR_PAGE_SIZE && bytes == TEST_PE_TAIL))) return DOOR_PE_IO;
    ++fixture->reads;
    const bool fail = offset && fixture->fail_read;
    for (size_t i = 0; i < (fail ? TEST_PE_SHORT_READ : bytes); ++i)
        out[i] = offset ? 0xa7 : 0x39;
    return fail ? DOOR_PE_IO : DOOR_PE_OK;
}

static bool test_pe_section_load(PagePool *pool, uint64_t root, unsigned expected_pages,
                                 bool fail_read) {
    TaskImage image;
    image.allocated = 0;
    /* This boot-only probe is serial. A large automatic aggregate can lower
     * to a libc memset call, which the freestanding image does not provide. */
    static PeReadFixture state;
    static const DoorPeLab fixture = {.reader = read_test_pe_section, .read_ctx = &state};
    state.fail_read = fail_read;
    state.reads = 0;
    const bool expect_complete = expected_pages == 2 && !fail_read;
    PePageRun run = {0};
    volatile unsigned char *physical[2] = {NULL, NULL};
    bool valid = false;
    if (prepare_task_image(&image, pool, root, door_user_blob, door_user_blob_end)) {
        const bool mapped = map_pe_file_run(&image, pool, &fixture, TEST_PE_SLOT, 0, 0,
                                            DOOR_PAGE_SIZE + TEST_PE_TAIL, PAGE_NX, &run);
        valid = mapped == expect_complete && run.slot == TEST_PE_SLOT &&
                run.mapped == expected_pages && state.reads == expected_pages;
        volatile uint64_t *leaf = image.frames[TABLE];
        const uint64_t rights = PAGE_PRESENT | PAGE_USER | PAGE_NX;
        for (unsigned p = 0; p < 2; ++p) {
            const uint64_t mapping = leaf[TEST_PE_SLOT + p];
            if (p >= expected_pages || (mapping & (rights | PAGE_WRITE)) != rights) {
                if (mapping || p < expected_pages) valid = false;
                continue;
            }
            physical[p] = (volatile unsigned char *)(mapping & PHYSICAL_FRAME_MASK);
            const unsigned filled = fail_read ? TEST_PE_SHORT_READ : TEST_PE_TAIL;
            for (unsigned i = 0; i < DOOR_PAGE_SIZE; ++i)
                if (physical[p][i] != (p ? (i < filled ? 0xa7 : 0) : 0x39))
                    valid = false;
        }
    }
    if (!release_pe_run(&image, pool, &run)) valid = false;
    if (image.allocated >= FRAME_COUNT &&
        (image.frames[TABLE][TEST_PE_SLOT] || image.frames[TABLE][TEST_PE_SLOT + 1]))
        valid = false;
    for (unsigned p = 0; p < 2; ++p)
        if (physical[p])
            for (unsigned i = 0; i < DOOR_PAGE_SIZE; ++i)
                if (physical[p][i]) valid = false;
    return release_task_image(&image, pool) && valid;
}

/* Only the VM lab runs this probe. It uses the real allocator and mapping
 * path; no kernel allocation policy or production memory limit is changed. */
bool door_task_pressure_selftest(PagePool *pool) {
    if (pool->pages <= FRAME_COUNT + 2) return false;
    PagePoolSnapshot original, held_snapshot;
    pool_snapshot(pool, &original);
    for (unsigned i = 0; i < DOOR_POOL_WORDS; ++i)
        if (original.used.words[i]) return false;

    const uint64_t kernel_cr3 = read_cr3();
    unsigned held = 0;
    bool success = false;
    for (; held < pool->pages;) {
        const uintptr_t page = pool_alloc(pool);
        if (!page) goto finish;
        ++held;
        if (page != pool->base + (uintptr_t)(held - 1) * DOOR_PAGE_SIZE)
            return false; /* Unexpected allocation ordering: fail boot. */
    }
    if (pool_alloc(pool)) return false; /* Allocator violated capacity. */

    for (unsigned free_pages = 0; free_pages <= FRAME_COUNT + 2; ++free_pages) {
        const unsigned expected = free_pages == FRAME_COUNT ? DOOR_PROBE_OK : DOOR_PROBE_FAILED;
        DoorUserFault fault;
        pool_snapshot(pool, &held_snapshot);
        if (free_pages <= FRAME_COUNT &&
            (door_run_isolated_user_probe(pool, false, &fault) != expected ||
             !pool_unchanged(pool, &held_snapshot) || read_cr3() != kernel_cr3))
            goto finish;
        if (free_pages >= FRAME_COUNT && free_pages <= FRAME_COUNT + 1 &&
            (!test_app_data_pressure(pool, kernel_cr3, free_pages > FRAME_COUNT) ||
             !pool_unchanged(pool, &held_snapshot) || read_cr3() != kernel_cr3))
            goto finish;
        if (free_pages >= FRAME_COUNT + 1 &&
            (!test_pe_section_load(pool, kernel_cr3, free_pages - FRAME_COUNT, false) ||
             !pool_unchanged(pool, &held_snapshot) || read_cr3() != kernel_cr3))
            goto finish;
        if (free_pages == FRAME_COUNT + 2) {
            /* Fail after dirtying part of the second page. Then retry from
             * the same exhausted pool: both mappings must have been freed. */
            if (!test_pe_section_load(pool, kernel_cr3, 2, true) ||
                !pool_unchanged(pool, &held_snapshot) || read_cr3() != kernel_cr3 ||
                !test_pe_section_load(pool, kernel_cr3, 2, false) ||
                !pool_unchanged(pool, &held_snapshot) || read_cr3() != kernel_cr3)
                goto finish;
        }
        if (free_pages < FRAME_COUNT + 2) {
            if (!pool_free(pool, pool->base + (uintptr_t)(held - 1) * DOOR_PAGE_SIZE))
                goto finish;
            --held;
        }
    }
    success = true;
finish:
    while (held) {
        --held;
        if (!pool_free(pool, pool->base + (uintptr_t)held * DOOR_PAGE_SIZE))
            success = false;
    }
    return success && pool_unchanged(pool, &original);
}
#endif

static bool in_preempt_loop(const UserContext *context) {
    const uintptr_t entry_ip = (uintptr_t)door_preempt_blob;
    const uintptr_t first = DOOR_USER_TEXT + ((uintptr_t)door_preempt_spin - entry_ip);
    const uintptr_t end = DOOR_USER_TEXT + ((uintptr_t)door_preempt_spin_end - entry_ip);
    return context->rip >= first && context->rip < end;
}

static void let_preempted_task_finish(TaskImage *image, UserContext *context) {
    image->frames[STACK][TABLE_ENTRIES - 2] = 1;
    context->rflags &= ~(uint64_t)USER_IF;
}

/* A cooperates, or is preempted; B can co-operate, finish, or fault. */
typedef enum { PAIR_COOPERATIVE, PAIR_FAULT, PAIR_MIXED } PairMode;

static bool test_task_pair(PagePool *pool, PairMode mode) {
    TaskImage image[2];
    image[0].allocated = image[1].allocated = 0;
    const uint64_t kernel_cr3 = read_cr3();
    PagePoolSnapshot used_before;
    pool_snapshot(pool, &used_before);
    uint64_t trace = 0;
    unsigned ready = 3, budget = 8;
    bool success = false, preempted = false;
    for (unsigned i = 0; i < 2; ++i) {
        const bool fault_image = mode == PAIR_FAULT && i == 1;
        const bool busy_image = mode == PAIR_MIXED && i == 0;
        const unsigned char *code = busy_image ? door_preempt_blob :
                                   fault_image ? door_sched_fault_blob : door_sched_blob;
        const unsigned char *end = busy_image ? door_preempt_blob_end :
                                  fault_image ? door_sched_fault_blob_end : door_sched_blob_end;
        if (!prepare_task_image(&image[i], pool, kernel_cr3, code, end)) goto done;
        init_user_context(&scheduled_context[i], UINT64_C(0x444f4f5200000000) | i);
        if (busy_image) scheduled_context[i].rflags |= USER_IF;
    }
    while (ready) {
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned bit = 1u << i;
            if (!(ready & bit)) continue;
            if (!budget--) goto done;
            const bool busy = mode == PAIR_MIXED && i == 0;
            const unsigned result = dispatch_task(&image[i], &scheduled_context[i],
                                                  kernel_cr3, busy && !preempted, DOOR_TASK_NATIVE_LAB, NULL);
            if (result < DOOR_PROBE_OK || result > DOOR_PROBE_PREEMPTED) goto done;
            trace = (trace << 5) | ((uint64_t)(i + 1) << 3) | result;
            if (result == DOOR_PROBE_PREEMPTED) {
                if (!busy || preempted || !in_preempt_loop(&scheduled_context[i])) goto done;
                preempted = true;
                let_preempted_task_finish(&image[i], &scheduled_context[i]);
                continue; /* Remains ready for the queue's next pass. */
            }
            if (result != DOOR_PROBE_YIELDED) {
                if (result == DOOR_PROBE_FAULT &&
                    (mode != PAIR_FAULT || i != 1 || door_user_fault.vector != 6))
                    goto done;
                if (!release_task_image(&image[i], pool)) goto done;
                ready &= ~bit;
            }
        }
    }
    /* Encoded traces check the queue order, not merely eventual completion. */
    const uint64_t mixed = (12u << 15) | (19u << 10) | (9u << 5) | 17u;
    const uint64_t cooperative = (11u << 20) | (19u << 15) | (11u << 10) |
                                 ((mode == PAIR_FAULT ? 18u : 17u) << 5) | 9u;
    success = trace == (mode == PAIR_MIXED ? mixed : cooperative);
done:
    for (unsigned i = 0; i < 2; ++i)
        if (!release_task_image(&image[i], pool)) success = false;
    return success && pool_unchanged(pool, &used_before);
}

bool door_scheduler_selftest(PagePool *pool) {
    return enable_nx() && legacy_fx_ready() &&
           test_task_pair(pool, PAIR_COOPERATIVE) && test_task_pair(pool, PAIR_FAULT);
}

bool door_preemption_selftest(PagePool *pool) {
    TaskImage image[2];
    image[0].allocated = image[1].allocated = 0;
    const uint64_t kernel_cr3 = read_cr3();
    PagePoolSnapshot used_before;
    pool_snapshot(pool, &used_before);
    bool success = false;
    if (!enable_nx() || !legacy_fx_ready()) return false;
    for (unsigned i = 0; i < 2; ++i) {
        if (!prepare_task_image(&image[i], pool, kernel_cr3,
                                door_preempt_blob, door_preempt_blob_end))
            goto done;
        init_user_context(&scheduled_context[i], UINT64_C(0x54494d4552000000) | i);
        scheduled_context[i].rflags |= USER_IF;
    }
    for (unsigned i = 0; i < 2; ++i)
        if (dispatch_task(&image[i], &scheduled_context[i], kernel_cr3, true, DOOR_TASK_NATIVE_LAB, NULL) !=
                DOOR_PROBE_PREEMPTED || !in_preempt_loop(&scheduled_context[i]))
            goto done;
    for (unsigned i = 0; i < 2; ++i) {
        let_preempted_task_finish(&image[i], &scheduled_context[i]);
        if (dispatch_task(&image[i], &scheduled_context[i], kernel_cr3, false, DOOR_TASK_NATIVE_LAB, NULL) != DOOR_PROBE_OK)
            goto done;
    }
    success = true;
done:
    for (unsigned i = 0; i < 2; ++i)
        if (!release_task_image(&image[i], pool)) success = false;
    return success && pool_unchanged(pool, &used_before) && test_task_pair(pool, PAIR_MIXED);
}
