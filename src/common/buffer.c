/*
 * buffer.c - the growable buffer and the list. See buffer.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "common/buffer.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"

/* A3s.dll 0x23421400 */
oo_buffer *oo_buffer_init(oo_buffer *b, int32_t count, int32_t elem)
{
    OO_COVER("buffer_init");
    b->step = (uint32_t)oo_imul32(count, elem);
    b->elem = (uint32_t)elem;
    b->data = NULL;
    b->bytes = 0;
    return b;
}

/* An unsigned 32-bit value on the x87 (fild, then 2^32 added at the
 * current precision when the sign bit is set). */
static x87_t from_u32(uint32_t v)
{
    x87_t x = x87_from_i32((int32_t)v);
    if ((int32_t)v < 0) x = x87_add(x, x87_from_f64(4294967296.0));
    return x;
}

/* ceil(need / step) as the original works it out: the quotient on the
 * x87, stored as a double, the runtime's ceil, then a 64-bit fistp with
 * truncation, of which the low 32 bits are used. */
static uint32_t steps_for(uint32_t need, uint32_t step)
{
    const x87_t a = from_u32(need), q = x87_div(a, from_u32(step));
    const double c = oo_crt_ceil(x87_to_f64(q));
    if (!(c > -9223372036854775808.0 && c < 9223372036854775808.0)) return 0; /* integer indefinite */
    return (uint32_t)(uint64_t)(int64_t)c;
}

/* A3s.dll 0x23421430 */
void *oo_buffer_reserve(oo_buffer *b, int32_t count)
{
    uint32_t need;
    void *p;

    OO_COVER("buffer_reserve");
    if (b->step == 0) return NULL;
    if (count == 0) return b->data;
    need = b->elem * (uint32_t)count;
    if (!b->data) {
        OO_COVER("buffer_reserve/new");
        b->bytes = b->step * steps_for(need, b->step);
        p = oo_plat_malloc(b->bytes);
        if (p) b->data = p;
    } else if (b->bytes < need || b->bytes >= b->step + need) {
        OO_COVER("buffer_reserve/resize");
        b->bytes = b->step * steps_for(need, b->step);
        p = oo_plat_realloc(b->data, b->bytes);
        if (p) b->data = p;
        else b->bytes = 0;
    }
    if (!b->data) b->bytes = 0;
    return b->data;
}

oo_buffer *oo_buffer_new(int32_t count, int32_t elem)
{
    oo_buffer *b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
    return b ? oo_buffer_init(b, count, elem) : NULL;
}

/* A3s.dll 0x234215A0. The two buffers' constructors are inlined; the
 * items' array has 4-byte elements: sizeof(void *) on x86. */
oo_list *oo_list_init(oo_list *l, uint32_t count, int32_t n, int32_t size)
{
    oo_buffer *b;
    uint32_t i, bytes;

    OO_COVER("list_init");
    l->item_size = size;
    l->item_count = n;
    l->initial = count;
    l->count = count;
    b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
    if (b) {
        b->step = l->initial * (uint32_t)sizeof(void *);
        b->elem = (uint32_t)sizeof(void *);
        b->data = NULL;
        b->bytes = 0;
    }
    l->items_buf = b;
    b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
    if (b) {
        b->step = l->initial;
        b->elem = 1;
        b->data = NULL;
        b->bytes = 0;
    }
    l->flags_buf = b;
    l->items = (void **)oo_buffer_reserve(l->items_buf, (int32_t)l->initial);
    l->flags = (uint8_t *)oo_buffer_reserve(l->flags_buf, (int32_t)l->initial);
    bytes = (uint32_t)oo_imul32(l->item_count, l->item_size);
    for (i = 0; i < l->initial; ++i) {
        l->items[i] = oo_plat_malloc(bytes);
        l->flags[i] = 0;
    }
    l->rd_item = 0;
    l->wr_item = 0;
    l->rd_pos = 0;
    l->wr_pos = 0;
    l->busy = 0;
    return l;
}

/* A3s.dll 0x23421680 */
void oo_list_reset(oo_list *l)
{
    uint32_t i = l->initial;

    OO_COVER("list_reset");
    if (i < l->count) {
        OO_COVER("list_reset/shrink");
        for (; i < l->count; ++i) {
            if (l->items[i]) {
                oo_plat_free(l->items[i]);
                l->items[i] = NULL;
            }
        }
        l->items = (void **)oo_buffer_reserve(l->items_buf, (int32_t)l->initial);
        l->flags = (uint8_t *)oo_buffer_reserve(l->flags_buf, (int32_t)l->initial);
        l->count = l->initial;
    }
    l->rd_item = 0;
    l->wr_item = 0;
    l->rd_pos = 0;
    l->wr_pos = 0;
    l->busy = 0;
}

/* A3s.dll 0x23422490 */
void oo_buffer_release(oo_buffer *b)
{
    OO_COVER("buffer_release");
    if (b->data) {
        oo_plat_free(b->data);
        b->data = NULL;
    }
    b->bytes = 0;
    b->step = 0;
    b->elem = 0;
}

void oo_buffer_delete(oo_buffer *b)
{
    oo_buffer_release(b);
    oo_plat_free(b);
}

/* A3s.dll 0x234224C0. The buffers' destructor is inlined here. */
void oo_list_destroy(oo_list *l)
{
    uint32_t i;

    OO_COVER("list_destroy");
    for (i = 0; i < l->count; ++i) {
        if (l->items[i]) {
            oo_plat_free(l->items[i]);
            l->items[i] = NULL;
        }
    }
    if (l->items_buf) {
        oo_buffer_delete(l->items_buf);
        l->items_buf = NULL;
        l->items = NULL;
    }
    if (l->flags_buf) {
        oo_buffer_delete(l->flags_buf);
        l->flags_buf = NULL;
        l->flags = NULL;
    }
}

/* A3s.dll 0x23421570 */
void oo_buffer_free(oo_buffer *b)
{
    OO_COVER("buffer_free");
    if (b->data) {
        oo_plat_free(b->data);
        b->data = NULL;
    }
    b->bytes = 0;
}

/* A3s.dll 0x234216F0 */
void oo_list_grow(oo_list *l, uint32_t n)
{
    const uint32_t count = l->count + n;
    const uint32_t bytes = (uint32_t)oo_imul32(l->item_size, l->item_count);
    uint32_t i;

    OO_COVER("list_grow");
    l->items = (void **)oo_buffer_reserve(l->items_buf, (int32_t)count);
    l->flags = (uint8_t *)oo_buffer_reserve(l->flags_buf, (int32_t)count);
    for (i = l->count; i < count; ++i) {
        l->items[i] = oo_plat_malloc(bytes);
        l->flags[i] = 0;
    }
    l->count = count;
}

/* A3s.dll 0x23421750 */
void oo_list_shift(oo_list *l, uint32_t from)
{
    uint32_t i;

    OO_COVER("list_shift");
    for (i = from; i < l->count - 1; ++i) {
        l->items[i] = l->items[i + 1];
        l->flags[i] = l->flags[i + 1];
    }
}

/* A3s.dll 0x23421790 */
void oo_list_remove(oo_list *l, uint32_t k)
{
    OO_COVER("list_remove");
    if (k >= l->count || l->count <= l->initial) return;
    OO_COVER("list_remove/free");
    oo_plat_free(l->items[k]);
    l->items[k] = NULL;
    oo_list_shift(l, k);
    l->count -= 1;
    l->items = (void **)oo_buffer_reserve(l->items_buf, (int32_t)l->count);
    l->flags = (uint8_t *)oo_buffer_reserve(l->flags_buf, (int32_t)l->count);
}

static int list_empty(const oo_list *l) { return l->wr_item == l->rd_item && l->wr_pos == l->rd_pos; }

/* A3s.dll 0x234217F0 */
uint8_t oo_list_peek(oo_list *l, void *out)
{
    const uint8_t *src;

    OO_COVER("list_peek");
    if (list_empty(l)) {
        l->rd_item = 0;
        l->wr_item = 0;
        l->rd_pos = 0;
        l->wr_pos = 0;
        return 0;
    }
    src = (const uint8_t *)l->items[l->rd_item] + (uint32_t)oo_imul32((int32_t)l->rd_pos, l->item_size);
    memcpy(out, src, (uint32_t)l->item_size);
    return 1;
}

/* A3s.dll 0x23421850. An emptied item is freed when there are more than
 * the initial number, or else moved to the end. */
uint8_t oo_list_advance(oo_list *l)
{
    const uint32_t k = l->rd_item;

    OO_COVER("list_advance");
    if (list_empty(l)) return 0;
    l->rd_pos += 1;
    if (l->rd_pos >= (uint32_t)l->item_count) {
        l->rd_pos = 0;
        if (l->count > l->initial) {
            OO_COVER("list_advance/free");
            oo_list_remove(l, k);
        } else {
            void *p = l->items[k];
            OO_COVER("list_advance/reuse");
            oo_list_shift(l, k);
            l->items[l->count - 1] = p;
            l->flags[l->count - 1] = 0;
        }
        l->wr_item -= 1;
    }
    if (l->busy != 0) l->busy -= 1;
    return 1;
}

/* A3s.dll 0x234218D0 */
uint8_t oo_list_get(oo_list *l, void *out)
{
    OO_COVER("list_get");
    if (!oo_list_peek(l, out)) return 0;
    oo_list_advance(l);
    return 1;
}

/* A3s.dll 0x234218F0 */
void oo_list_push(oo_list *l, const void *in)
{
    uint8_t *dst;

    OO_COVER("list_push");
    dst = (uint8_t *)l->items[l->wr_item] + (uint32_t)oo_imul32((int32_t)l->wr_pos, l->item_size);
    l->flags[l->wr_item] = 1;
    memcpy(dst, in, (uint32_t)l->item_size);
    l->wr_pos += 1;
    l->busy += 1;
    if (l->wr_pos < (uint32_t)l->item_count) return;
    l->wr_item += 1;
    l->wr_pos = 0;
    if (l->wr_item < l->count) return;
    OO_COVER("list_push/grow");
    oo_list_grow(l, 1);
}
