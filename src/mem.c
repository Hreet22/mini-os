/* Memory manager: first-fit heap with block splitting + coalescing. */
#include "kernel.h"

#define MAGIC_FREE 0xF4EEF4EEu
#define MAGIC_USED 0xA110CA7Eu

typedef struct blk { uint32_t size; uint32_t magic; struct blk *next; uint32_t pad; } blk_t; /* 16 B */

static blk_t *head;
static uint8_t *heap_lo, *heap_hi;

void mem_init(void *start, void *end)
{
    heap_lo = (uint8_t *)(((uint32_t)start + 15u) & ~15u);
    heap_hi = (uint8_t *)((uint32_t)end & ~15u);
    head = (blk_t *)heap_lo;
    head->size = (uint32_t)(heap_hi - heap_lo) - sizeof(blk_t);
    head->magic = MAGIC_FREE;
    head->next = 0;
}

void *kmalloc(uint32_t n)
{
    n = (n + 7u) & ~7u;
    if (!n) return 0;
    for (blk_t *b = head; b; b = b->next) {
        if (b->magic != MAGIC_FREE || b->size < n) continue;
        if (b->size >= n + sizeof(blk_t) + 16) {            /* split */
            blk_t *r = (blk_t *)((uint8_t *)(b + 1) + n);
            r->size = b->size - n - sizeof(blk_t);
            r->magic = MAGIC_FREE; r->next = b->next;
            b->size = n; b->next = r;
        }
        b->magic = MAGIC_USED;
        return b + 1;
    }
    return 0;
}

void kfree(void *p)
{
    if (!p) return;
    blk_t *b = (blk_t *)p - 1;
    if ((uint8_t *)b < heap_lo || (uint8_t *)p >= heap_hi || b->magic != MAGIC_USED) {
        kprintf("[KERNEL] kfree: invalid/double free of %x ignored\n", (uint32_t)p);
        return;
    }
    b->magic = MAGIC_FREE;
    for (blk_t *c = head; c && c->next; ) {                 /* coalesce */
        if (c->magic == MAGIC_FREE && c->next->magic == MAGIC_FREE) {
            c->size += sizeof(blk_t) + c->next->size;
            c->next = c->next->next;
        } else c = c->next;
    }
}

void mem_dump(void)
{
    uint32_t used = 0, fre = 0, big = 0, nb = 0;
    for (blk_t *b = head; b; b = b->next) {
        nb++;
        if (b->magic == MAGIC_FREE) { fre += b->size; if (b->size > big) big = b->size; }
        else used += b->size;
    }
    kprintf("  heap: used=%u B  free=%u B  largest-free=%u B  blocks=%u\n", used, fre, big, nb);
}
