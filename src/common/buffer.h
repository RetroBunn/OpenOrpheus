/*
 * buffer.h - the engine's growable buffer and the list built on two of
 * them. Decompiled from A3s.dll 3.06.
 *
 * The original allocates both with operator new and frees them, and the
 * memory they hold, with the runtime's free (src/platform.h).
 */
#ifndef OO_COMMON_BUFFER_H
#define OO_COMMON_BUFFER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A growable buffer (16 bytes on x86). It grows in steps of `step` bytes. */
typedef struct oo_buffer {
    void *data;     /* +0x0 */
    uint32_t step;  /* +0x4  bytes it grows by; 0: it never allocates */
    uint32_t elem;  /* +0x8  bytes per element */
    uint32_t bytes; /* +0xC  bytes allocated */
} oo_buffer;

/* A queue of elements of item_size bytes, kept in items of item_count
 * elements each, every item a block from malloc (0x34 bytes on x86).
 * Elements are added at the write position and taken at the read
 * position; an item emptied by reading is freed, or moved to the end for
 * reuse while there are no more than the initial number. The unit queue
 * is one. */
typedef struct oo_list {
    oo_buffer *items_buf;  /* +0x00  holds items[] */
    oo_buffer *flags_buf;  /* +0x04  holds flags[] */
    void **items;          /* +0x08  items_buf's data */
    uint8_t *flags;        /* +0x0C  (?) one byte per item; flags_buf's data */
    uint32_t count;        /* +0x10  items */
    uint32_t rd_item;      /* +0x14  where the next element is read: item, */
    uint32_t wr_item;      /* +0x18  where the next one is written: item, */
    uint32_t rd_pos;       /* +0x1C  read: element in the item */
    uint32_t wr_pos;       /* +0x20  written: element in the item */
    int32_t item_count;    /* +0x24  elements in an item */
    int32_t item_size;     /* +0x28  bytes per element */
    int32_t busy;          /* +0x2C  elements in the queue */
    uint32_t initial;      /* +0x30  items it starts with and is reset to */
} oo_list;

/* Construct a buffer for elements of `elem` bytes that grows `count`
 * elements at a time. Returns b. (0x23421400) */
oo_buffer *oo_buffer_init(oo_buffer *b, int32_t count, int32_t elem);

/*
 * Make room for `count` elements and return the data: the memory is
 * (re)allocated to step * ceil(count * elem / step) bytes when there is
 * none, too little, or a whole step or more too much. The quotient goes
 * through the x87 at the current precision. NULL (and bytes 0) when the
 * buffer cannot grow (step 0) or there is no memory; count 0 returns the
 * data as it is. (0x23421430)
 */
void *oo_buffer_reserve(oo_buffer *b, int32_t count);

/* Free the buffer's memory and clear it. (0x23422490) */
void oo_buffer_release(oo_buffer *b);

/* What the original's `new oo_buffer(count, elem)` does, written out or
 * inlined at its call sites: operator new, then oo_buffer_init; NULL when
 * there is no memory. Not a function of its own. */
oo_buffer *oo_buffer_new(int32_t count, int32_t elem);

/* What the original's `delete b` does, written out or inlined at its call
 * sites: oo_buffer_release, then free b. Not a function of its own. */
void oo_buffer_delete(oo_buffer *b);

/* Construct a list of `count` items of n elements of `size` bytes each.
 * Returns l. (0x234215A0) */
oo_list *oo_list_init(oo_list *l, uint32_t count, int32_t n, int32_t size);

/* Free the items beyond the initial ones and clear the list. (0x23421680) */
void oo_list_reset(oo_list *l);

/* Free every item and both buffers, and clear the list. (0x234224C0) */
void oo_list_destroy(oo_list *l);

/* Free the buffer's memory, keeping its step and element size.
 * (0x23421570) */
void oo_buffer_free(oo_buffer *b);

/* Add n items at the end. (0x234216F0) */
void oo_list_grow(oo_list *l, uint32_t n);

/* Move the items after `from` down one place. (0x23421750) */
void oo_list_shift(oo_list *l, uint32_t from);

/* Free the item `k` and close the gap, while there are more items than
 * the initial number. (0x23421790) */
void oo_list_remove(oo_list *l, uint32_t k);

/* Copy the element at the read position to `out`: 0 when the queue is
 * empty (which also puts both positions back to the start). (0x234217F0) */
uint8_t oo_list_peek(oo_list *l, void *out);

/* Step the read position past one element: 0 when the queue is empty.
 * (0x23421850) */
uint8_t oo_list_advance(oo_list *l);

/* oo_list_peek, then oo_list_advance. (0x234218D0) */
uint8_t oo_list_get(oo_list *l, void *out);

/* Add an element at the write position, with a new item when the last one
 * fills. (0x234218F0) */
void oo_list_push(oo_list *l, const void *in);

#ifdef __cplusplus
}
#endif

#endif /* OO_COMMON_BUFFER_H */
