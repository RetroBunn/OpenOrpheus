/*
 * select.c - unit selection for the natural voices. See select.h.
 * Decompiled from A3s.dll 3.06; integer arithmetic only, all of it 32-bit
 * and wrapping, with unsigned comparisons and divisions where the original
 * has them.
 */
#include "synth/select.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "platform.h"
#include "synth/lunt.h"

/* A3s.dll 0x234203F0: the tree as the engine is loaded, its buffers and
 * arrays none. */
void oo_tree_construct(oo_tree *t)
{
    OO_COVER("tree_construct");
    t->link_buf = NULL;
    t->links = NULL;
    t->node_buf = NULL;
    t->nodes = NULL;
    t->link_free_buf = NULL;
    t->link_free = NULL;
    t->node_free_buf = NULL;
    t->node_free = NULL;
}

/* A3s.dll 0x23420410: link i back on the free ring, unless the ring is
 * full. */
static void link_release(oo_tree *t, uint32_t i)
{
    if (i >= t->link_cap || t->link_put == t->link_take) return;
    t->link_free[t->link_put] = i;
    t->link_put = (t->link_put + 1) % t->link_cap;
    t->links[i].node = -1;
    t->links[i].next = -1;
    t->links[i].prev = -1;
}

/* A3s.dll 0x23420460 */
static void node_reset(oo_tree *t, uint32_t i)
{
    oo_tree_node *n = &t->nodes[i];
    n->first = -1;
    n->parent = -1;
    n->cost = 0;
    n->target = 0;
    n->before = 0;
    n->after = 0;
    n->join = 0;
    n->cand = -1;
}

/* A3s.dll 0x234204C0 */
static void node_release(oo_tree *t, uint32_t i)
{
    if (i >= t->node_cap || t->node_put == t->node_take) return;
    t->node_free[t->node_put] = i;
    t->node_put = (t->node_put + 1) % t->node_cap;
    node_reset(t, i);
}

/* A3s.dll 0x234204F0, 0x23420580: room for 1000 more links or nodes, the
 * ring starting again with the next free one and then the new ones. */
static int32_t links_grow(oo_tree *t)
{
    uint32_t v;
    OO_COVER("tree_links_grow");
    t->links = (oo_tree_link *)oo_buffer_reserve(t->link_buf, (int32_t)(t->link_cap + 1000));
    t->link_free = (uint32_t *)oo_buffer_reserve(t->link_free_buf, (int32_t)(t->link_cap + 1000));
    if (!t->links || !t->link_free) return 0;
    t->link_free[0] = t->link_free[t->link_take];
    v = t->link_cap;
    t->link_take = 0;
    t->link_put = 1;
    if (v < v + 1000) {
        do {
            t->link_free[t->link_put++] = v++;
        } while (v < t->link_cap + 1000);
    }
    t->link_cap += 1000;
    return 1;
}

static int32_t nodes_grow(oo_tree *t)
{
    uint32_t v;
    OO_COVER("tree_nodes_grow");
    t->nodes = (oo_tree_node *)oo_buffer_reserve(t->node_buf, (int32_t)(t->node_cap + 1000));
    t->node_free = (uint32_t *)oo_buffer_reserve(t->node_free_buf, (int32_t)(t->node_cap + 1000));
    if (!t->nodes || !t->node_free) return 0;
    t->node_free[0] = t->node_free[t->node_take];
    v = t->node_cap;
    t->node_take = 0;
    t->node_put = 1;
    if (v < v + 1000) {
        do {
            t->node_free[t->node_put++] = v++;
        } while (v < t->node_cap + 1000);
    }
    t->node_cap += 1000;
    return 1;
}

/* A3s.dll 0x23420690, 0x234206F0: a free link or node, the arrays grown
 * when its ring would run dry. */
static int32_t link_take(oo_tree *t)
{
    uint32_t i;
    if (t->link_put == 0 ? t->link_take == t->link_cap - 1 : t->link_take == t->link_put - 1) links_grow(t);
    i = t->link_free[t->link_take];
    t->link_take = (t->link_take + 1) % t->link_cap;
    t->links[i].node = -1;
    t->links[i].next = -1;
    t->links[i].prev = -1;
    return (int32_t)i;
}

static int32_t node_take(oo_tree *t)
{
    uint32_t i;
    if (t->node_put == 0 ? t->node_take == t->node_cap - 1 : t->node_take == t->node_put - 1) nodes_grow(t);
    i = t->node_free[t->node_take];
    t->node_take = (t->node_take + 1) % t->node_cap;
    node_reset(t, i);
    return (int32_t)i;
}

/* A3s.dll 0x23420610 */
void oo_tree_free(oo_tree *t)
{
    OO_COVER("tree_free");
    if (t->link_buf) {
        oo_buffer_release(t->link_buf);
        oo_plat_free(t->link_buf);
        t->link_buf = NULL;
    }
    if (t->node_buf) {
        oo_buffer_release(t->node_buf);
        oo_plat_free(t->node_buf);
        t->node_buf = NULL;
    }
    if (t->link_free_buf) {
        oo_buffer_release(t->link_free_buf);
        oo_plat_free(t->link_free_buf);
        t->link_free_buf = NULL;
    }
    if (t->node_free_buf) {
        oo_buffer_release(t->node_free_buf);
        oo_plat_free(t->node_free_buf);
        t->node_free_buf = NULL;
    }
    t->links = NULL;
    t->nodes = NULL;
    t->link_free = NULL;
    t->node_free = NULL;
}

/* a growable buffer of `elem`-byte elements, 1000 at a time */
static oo_buffer *new_buffer(int32_t elem)
{
    oo_buffer *b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
    return b ? oo_buffer_init(b, 1000, elem) : NULL;
}

/* A3s.dll 0x23420780 */
int32_t oo_tree_init(oo_tree *t)
{
    uint32_t i;

    OO_COVER("tree_init");
    if (t->link_buf || t->node_buf || t->link_free_buf || t->node_free_buf) oo_tree_free(t);
    t->link_buf = new_buffer(12);
    t->node_buf = new_buffer(32);
    t->link_free_buf = new_buffer(4);
    t->node_free_buf = new_buffer(4);
    if (t->link_buf && t->node_buf && t->link_free_buf && t->node_free_buf) {
        t->links = (oo_tree_link *)oo_buffer_reserve(t->link_buf, 1000);
        t->nodes = (oo_tree_node *)oo_buffer_reserve(t->node_buf, 1000);
        t->link_free = (uint32_t *)oo_buffer_reserve(t->link_free_buf, 1000);
        t->node_free = (uint32_t *)oo_buffer_reserve(t->node_free_buf, 1000);
        if (t->links && t->nodes && t->link_free && t->node_free) {
            for (i = 0; i < 1000; ++i) {
                t->node_free[i] = i;
                t->link_free[i] = i;
            }
            t->node_take = 0;
            t->link_take = 0;
            t->node_put = 0;
            t->link_put = 0;
            t->node_cap = 1000;
            t->link_cap = 1000;
            return 1;
        }
    }
    OO_COVER("tree_init/no_memory");
    oo_tree_free(t);
    return 0;
}

/* A3s.dll 0x23421150 */
int32_t oo_tree_link_after(int32_t after)
{
    oo_tree *t = oo_global_tree();
    const int32_t i = link_take(t);

    OO_COVER("tree_link_after");
    if (i != -1 && after != -1) {
        t->links[i].prev = after;
        t->links[i].next = t->links[after].next;
        if (t->links[after].next != -1) t->links[t->links[after].next].prev = i;
        t->links[after].next = i;
    }
    return i;
}

/* A3s.dll 0x234211C0 */
void oo_tree_link_remove(int32_t i)
{
    oo_tree *t = oo_global_tree();

    OO_COVER("tree_link_remove");
    if (i == -1) return;
    if (t->links[i].prev != -1) t->links[t->links[i].prev].next = t->links[i].next;
    if (t->links[i].next != -1) t->links[t->links[i].next].prev = t->links[i].prev;
    link_release(t, (uint32_t)i);
}

/* A3s.dll 0x23421220 */
int32_t oo_tree_add_child(int32_t parent)
{
    oo_tree *t = oo_global_tree();
    const int32_t n = node_take(t);
    int32_t l;

    OO_COVER("tree_add_child");
    if (n == -1) return n;
    t->nodes[n].parent = parent;
    if (parent != -1) {
        l = oo_tree_link_after(t->nodes[parent].first);
        t->links[l].node = n;
        if (t->nodes[parent].first == -1) t->nodes[parent].first = l;
    }
    return n;
}

/* A3s.dll 0x23421290 */
void oo_tree_delete(int32_t node)
{
    oo_tree *t = oo_global_tree();
    int32_t l, parent;

    OO_COVER("tree_delete");
    if (node == -1) return;
    /* the first child, its first child and so on down */
    l = t->nodes[node].first;
    while (l != -1 && t->links[l].node != -1) {
        const int32_t child = t->links[l].node, below = t->nodes[child].first;
        OO_COVER("tree_delete/child");
        node_release(t, (uint32_t)child);
        if (t->links[l].prev != -1) t->links[t->links[l].prev].next = t->links[l].next;
        if (t->links[l].next != -1) t->links[t->links[l].next].prev = t->links[l].prev;
        link_release(t, (uint32_t)l);
        l = below;
    }
    /* out of its parent's list */
    parent = t->nodes[node].parent;
    if (parent != -1) {
        const int32_t first = t->nodes[parent].first;
        int32_t i = first;
        OO_COVER("tree_delete/parent");
        while (i != -1 && t->links[i].node != node) i = t->links[i].next;
        if (i == first) t->nodes[parent].first = t->links[i].next;
        oo_tree_link_remove(i);
    }
    node_release(t, (uint32_t)node);
}

/* A3s.dll 0x23421390 */
int32_t oo_tree_prune(int32_t node)
{
    oo_tree *t = oo_global_tree();
    int32_t top = node, p;

    OO_COVER("tree_prune");
    if (t->nodes[node].first != -1) return -1;
    for (p = t->nodes[node].parent; p != -1; p = t->nodes[p].parent) {
        const oo_tree_link *only = &t->links[t->nodes[p].first];
        if (only->prev != -1 || only->next != -1) break;
        top = p;
    }
    oo_tree_delete(top);
    return top;
}

/* ---- the search ---- */

/* the voice's tables, little-endian words */
static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int16_t rd16le(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }

/* n words from byte `off` of a record */
static void words_at(uint16_t *w, const void *rec, size_t off, int n)
{
    memcpy(w, (const uint8_t *)rec + off, 2 * (size_t)n);
}

/* How far apart n words of a position and of a segment are: the weighted
 * differences, over `div`, rounded. The words both 0xFFFF but different
 * would cost 5000: the original tests for it, but it cannot happen. */
static uint32_t word_distance(const uint16_t *a, const uint16_t *b, const uint16_t *w, int n, uint32_t div)
{
    int32_t sum = 0;
    int i;
    for (i = 0; i < n; ++i) {
        if (a[i] == b[i]) continue;
        if (a[i] == 0xFFFF && b[i] == a[i]) sum = oo_add32(sum, 5000);
        else sum = oo_add32(sum, oo_imul32(oo_abs32((int32_t)a[i] - (int32_t)b[i]), (int32_t)w[i]));
    }
    if (!div) return 0;
    return (uint32_t)oo_add32(sum, oo_half_abs((int32_t)div)) / div;
}

/* A3s.dll 0x2341F620: a position's seven words from +0x06 against a
 * segment's from +0x1C (its durations and more), with the voice's WPRO and
 * NPRO weights. */
static uint32_t prosody_cost(const oo_position *p, const oo_segment *seg, const oo_voice_header *v)
{
    uint16_t a[7], b[7];
    OO_COVER("search_prosody_cost");
    words_at(a, p, offsetof(oo_position, w06), 7);
    words_at(b, seg, offsetof(oo_segment, w1C), 7);
    return word_distance(a, b, v->pro_scale, 7, (uint32_t)v->weight);
}

/* A3s.dll 0x2341F6B0: a position's eleven words from +0x88 (its join and
 * kind) against a segment's parameters, with the WPHO and NPHO weights. */
static uint32_t phoneme_cost(const oo_position *p, const oo_segment *seg, const oo_voice_header *v)
{
    uint16_t a[11];
    OO_COVER("search_phoneme_cost");
    words_at(a, p, offsetof(oo_position, join), 11);
    return word_distance(a, seg->params, v->pho_scale, 11, (uint32_t)v->weight);
}

/* A3s.dll 0x2340D950: how far apart two units' analyses are, their 16
 * words weighted with WANL and NANL (signed). */
static uint32_t unit_distance(const oo_unit_record *a, const oo_unit_record *b, const oo_voice_header *v)
{
    const uint32_t div = (uint32_t)v->weight;
    int32_t sum = 0;
    int i;
    OO_COVER("search_unit_distance");
    if (!div) return 0;
    for (i = 0; i < 16; ++i) {
        const int32_t x = i ? a->params[i - 1] : a->peak, y = i ? b->params[i - 1] : b->peak;
        sum = oo_add32(sum, oo_imul32((int16_t)v->anl_scale[i], oo_abs32(x - y)));
    }
    return (uint32_t)oo_add32(sum, oo_half_abs((int32_t)div)) / div;
}

/* A3s.dll 0x2341F7E0: a new end, a child of the end at link `from` with
 * these costs, at the head of the list. 0 when out of memory. */
static int32_t add_end(oo_search *s, int32_t from, int32_t cand, int32_t target, int32_t before, int32_t after,
                       int32_t join, uint32_t cost)
{
    oo_tree *t = oo_global_tree();
    const int32_t n = oo_tree_add_child(t->links[from].node);
    int32_t l;

    OO_COVER("search_add_end");
    if (n == -1) return 0;
    t->nodes[n].cand = cand;
    t->nodes[n].target = target;
    t->nodes[n].before = before;
    t->nodes[n].after = after;
    t->nodes[n].join = join;
    t->nodes[n].cost = cost;
    l = oo_tree_link_after(-1);
    if (l == -1) return 0;
    t->links[l].node = n;
    t->links[l].next = s->ends;
    if (s->ends != -1) t->links[s->ends].prev = l;
    s->ends = l;
    return 1;
}

/* A3s.dll 0x2341F740 */
int32_t oo_search_start(oo_search *s)
{
    oo_tree *t = oo_global_tree();

    OO_COVER("search_start");
    oo_tree_init(t); /* the original goes on when it fails */
    s->root = oo_tree_add_child(-1);
    if (s->root == -1) return 0;
    t->nodes[s->root].cost = 0;
    t->nodes[s->root].cand = -1;
    s->ends = oo_tree_link_after(-1);
    if (s->ends == -1) return 0;
    t->links[s->ends].node = s->root;
    s->prev = -1;
    return 1;
}

/* A3s.dll 0x2341F7C0 */
int32_t oo_search_end(oo_search *s)
{
    OO_COVER("search_end");
    oo_tree_free(oo_global_tree());
    s->ends = -1;
    return 1;
}

/* A3s.dll 0x2341FAE0 */
int32_t oo_search_free_list(int32_t link)
{
    oo_tree *t = oo_global_tree();

    OO_COVER("search_free_list");
    while (link != -1) {
        const int32_t next = t->links[link].next;
        oo_tree_link_remove(link);
        link = next;
    }
    return link;
}

/* A3s.dll 0x2341FB10 */
int32_t oo_search_no_rule(oo_search *s, oo_position *p)
{
    oo_tree *t = oo_global_tree();
    int32_t l, added = 0;

    OO_COVER("search_no_rule");
    s->prev = s->ends;
    s->ends = -1;
    memcpy((uint8_t *)p + offsetof(oo_position, join), oo_global_no_params(), 24);
    /* its costs from four words at 0x2347D748 that nothing writes: zeros */
    for (l = s->prev; l != -1; l = t->links[l].next) added += add_end(s, l, -1, 0, 0, 0, 0, 0);
    oo_search_free_list(s->prev);
    s->prev = -1;
    return added;
}

/* A3s.dll 0x2341FBF0. An end is kept, in order, only when it is cheaper
 * than the dearest kept so far, even while there is room: the others are
 * pruned. One pushed off the end of a full list is dropped without being
 * pruned, as in the original. */
int32_t oo_search_keep(oo_search *s, uint32_t keep)
{
    oo_tree *t = oo_global_tree();
    const uint64_t bytes = (uint64_t)(uint32_t)(keep + 1u) * 4u; /* operator new's size, all ones on overflow */
    int32_t *best = (int32_t *)oo_plat_new(bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes);
    uint32_t n = 0, i, j;
    int32_t l;

    OO_COVER("search_keep");
    if (!best) return -1;
    for (l = s->ends; l != -1; l = t->links[l].next) {
        const int32_t node = t->links[l].node;
        if (n && t->nodes[node].cost >= t->nodes[best[n - 1]].cost) {
            OO_COVER("search_keep/prune");
            oo_tree_prune(node);
            continue;
        }
        for (i = 0; i < n; ++i)
            if (t->nodes[best[i]].cost >= t->nodes[node].cost) break;
        for (j = n; j > i; --j) best[j] = best[j - 1];
        best[i] = node;
        if (n < keep) ++n;
    }
    for (l = s->ends; l != -1;) {
        const int32_t next = t->links[l].next;
        oo_tree_link_remove(l);
        l = next;
    }
    s->ends = -1;
    for (; n; --n) {
        l = oo_tree_link_after(-1);
        if (l == -1) {
            oo_plat_free(best);
            return -1;
        }
        t->links[l].node = best[n - 1];
        t->links[l].next = s->ends;
        if (s->ends != -1) t->links[s->ends].prev = l;
        s->ends = l;
    }
    oo_plat_free(best);
    /* with no ends left (never: there is always one) the original reads the
     * word before the links */
    return t->links[s->ends].node;
}

/* A3s.dll 0x2341F8A0 */
int32_t oo_search_path(int32_t node)
{
    oo_tree *t = oo_global_tree();
    int32_t head = oo_tree_link_after(-1);

    OO_COVER("search_path");
    if (head == -1) return head;
    t->links[head].node = node;
    while (t->nodes[t->links[head].node].parent != -1) {
        const int32_t l = oo_tree_link_after(-1);
        if (l == -1) {
            oo_tree_link_remove(head);
            return -1;
        }
        t->links[l].node = t->nodes[t->links[head].node].parent;
        t->links[l].next = head;
        t->links[head].prev = l;
        head = l;
    }
    return head;
}

/* A3s.dll 0x2341F970 */
void oo_search_apply(const oo_voice_header *v, int32_t path, oo_position *p)
{
    const oo_tree *t = oo_global_tree();
    int32_t l;

    OO_COVER("search_apply");
    for (l = path; l != -1; l = t->links[l].next) {
        const oo_tree_node *n = &t->nodes[t->links[l].node];
        if (n->cand == -1) {
            OO_COVER("search_apply/none");
            p->segment = 0xFFFFFFFFu;
            p->unit = -1;
            p->first_sample = -1;
            p->cost_target = n->target;
            p->cost_before = n->before;
            p->cost_after = n->after;
            p->cost_join = n->join;
            ++p;
        } else {
            const uint8_t *rec = v->uhdr + 8 * (ptrdiff_t)n->cand;
            int32_t seg = (int32_t)rd32le(rec + 4), k;
            for (k = 0; k < rd16le(rec); ++k, ++seg, ++p) {
                const oo_segment *g = &v->segments[seg];
                p->segment = (uint32_t)seg;
                p->unit_count = g->unit_count;
                p->seek_ms = g->duration;
                p->unit = g->unit;
                p->first_sample = g->link;
                p->cost_target = n->target;
                p->cost_before = n->before;
                p->cost_after = n->after;
                p->cost_join = n->join;
            }
        }
    }
}

/* A3s.dll 0x2341FDD0 */
int32_t oo_search_add(oo_search *s, const oo_voice_header *v, int32_t entry, oo_position *positions, int32_t k,
                      int32_t last)
{
    oo_tree *t = oo_global_tree();
    const oo_segment *const no_seg = oo_global_no_segment();
    const oo_unit_record *const no_unit = oo_global_default_unit();
    const uint8_t *const list = v->lcnd + 4 * (ptrdiff_t)entry;
    const uint32_t count = rd32le(list);
    uint32_t added = 0, worst_cost = 0x7FFFFFFF, c;
    int32_t worst = -1, l;

    OO_COVER("search_add");
    if (!count) {
        OO_COVER("search_add/no_candidates");
        return oo_search_no_rule(s, &positions[k]);
    }
    s->prev = s->ends;
    s->ends = -1;
    for (c = 0; c < count; ++c) {
        const int32_t cand = (int32_t)rd32le(list + 4 + 4 * (ptrdiff_t)c);
        const uint8_t *const rec = v->uhdr + 8 * (ptrdiff_t)cand;
        const uint32_t first = rd32le(rec + 4);
        const int32_t segs = rd16le(rec);
        const oo_segment *const seg0 = v->segments + (int32_t)first;
        const oo_segment *before_seg, *after_seg;
        const oo_position *pb, *pa;
        int32_t target = 0, before = 0, after = 0, path_cost, i; /* target from a word nothing writes (0x2347D748) */
        uint32_t step;
        int weight;

        /* against the positions it covers; those past the last count as the last */
        for (i = 0; i < segs; ++i) {
            const oo_position *p = i + k <= last ? &positions[k + i] : &positions[last];
            if (i + k > last) OO_COVER("search_add/past_last");
            target = oo_add32(target, (int32_t)prosody_cost(p, &seg0[i], v));
        }
        /* the two positions before, unless a boundary stops them, against
         * the segments before its first; the two after against those after
         * its last. Off the blank segment, the original goes on to the 56
         * bytes before or after it. */
        pb = &positions[k];
        pa = segs + k - 1 <= last ? &positions[k + segs - 1] : &positions[last];
        before_seg = seg0;
        after_seg = seg0 + segs - 1;
        for (step = 1, weight = 200; weight >= 100; ++step, weight -= 100) {
            if (pb->code != 0xE7FF) --pb;
            if (pa->code != 0xE7FF) ++pa;
            if (before_seg == no_seg && first >= step) OO_COVER("search_add/off_blank_before");
            before_seg = first >= step && before_seg->unit_count ? before_seg - 1 : no_seg;
            if (after_seg == no_seg) OO_COVER("search_add/off_blank_after");
            after_seg = after_seg->unit_count ? after_seg + 1 : no_seg;
            before = oo_add32(before, oo_imul32((int32_t)phoneme_cost(pb, before_seg, v), weight / 3));
            after = oo_add32(after, oo_imul32((int32_t)phoneme_cost(pa, after_seg, v), weight / 3));
        }
        path_cost = oo_add32(oo_add32(after, before), target);

        /* after every end: the join of the end's candidate (its first
         * segment's last units) with the segment before this one's first.
         * The original carries path_cost on from one end to the next. */
        before_seg = first > 0 ? seg0 - 1 : no_seg;
        l = s->prev;
        while (l != -1) {
            const int32_t node = t->links[l].node;
            const int32_t prev_cand = t->nodes[node].cand;
            const uint8_t *prec;
            const oo_segment *pseg;
            const oo_unit_record *ua, *ub;
            uint32_t len, n, join, total;
            int32_t sum = 0;
            int follows;

            if (prev_cand == -1) {
                OO_COVER("search_add/no_candidate_before");
                prec = oo_global_no_candidate();
                pseg = no_seg;
            } else {
                prec = v->uhdr + 8 * (ptrdiff_t)prev_cand;
                pseg = v->segments + (int32_t)rd32le(prec + 4);
            }
            {
                const uint32_t ca = (uint32_t)(int32_t)pseg->unit_count, cb = (uint32_t)(int32_t)before_seg->unit_count;
                len = (ca < cb ? ca : cb) >> 2;
                if (len < 1) len = 1;
                follows = first == (uint32_t)oo_add32(rd16le(prec), (int32_t)rd32le(prec + 4));
                ua = pseg->unit == -1 ? no_unit : v->units + oo_sub32(oo_add32(pseg->unit, (int32_t)ca), 1);
                ub = before_seg->unit == -1 ? no_unit : v->units + oo_sub32(oo_add32(before_seg->unit, (int32_t)cb), 1);
            }
            for (n = len; n; --n) {
                sum = oo_add32(sum, (int32_t)unit_distance(ua, ub, v));
                if (ua != no_unit) --ua;
                if (ub != no_unit) --ub;
            }
            join = ((len >> 1) + (uint32_t)sum) / len;
            path_cost = oo_add32(path_cost, (int32_t)join);
            if (follows) {
                OO_COVER("search_add/follows");
                path_cost = (int32_t)((uint32_t)path_cost >> 1);
            }
            total = (uint32_t)path_cost;
            if (node != -1) {
                total = t->nodes[node].cost + (uint32_t)path_cost;
                if (total < (uint32_t)path_cost) {
                    OO_COVER("search_add/overflow");
                    total = 0xFFFFFFFFu;
                }
            }
            if (total < worst_cost) {
                /* full: the dearest new end makes room */
                if (added >= 20 && worst != -1 && t->links[worst].node != -1) {
                    OO_COVER("search_add/replace");
                    oo_tree_delete(t->links[worst].node);
                    if (t->links[worst].prev == -1) s->ends = t->links[worst].next;
                    oo_tree_link_remove(worst);
                    --added;
                }
            } else if (added >= 20) {
                OO_COVER("search_add/full");
                l = t->links[l].next;
                continue;
            }
            {
                const int32_t r = add_end(s, l, cand, target, before, after, (int32_t)join, total);
                if (!r) return 0;
                added += (uint32_t)r;
            }
            l = t->links[l].next;
            /* the dearest of the new ends */
            worst_cost = 0;
            {
                int32_t e = s->ends;
                uint32_t seen = 0, most = 0;
                if (e != -1) {
                    do {
                        const oo_tree_link *x = &t->links[e];
                        if (t->nodes[x->node].cost > most) {
                            most = t->nodes[x->node].cost;
                            worst = e;
                        }
                        e = x->next;
                        ++seen;
                    } while (seen <= added && e != -1);
                    worst_cost = most;
                }
            }
        }
    }
    /* the ends before that have no children now */
    for (l = s->prev; l != -1; l = t->links[l].next) {
        const int32_t node = t->links[l].node;
        if (t->nodes[node].first == -1) {
            OO_COVER("search_add/prune");
            oo_tree_prune(node);
        }
    }
    oo_search_free_list(s->prev);
    s->prev = -1;
    return (int32_t)added;
}

/* A3s.dll 0x2340E110 */
int32_t oo_synth_select_units(oo_synth *s)
{
    oo_search *const search = &s->search;
    int32_t k = 2, steps = 0, path;

    OO_COVER("synth_select_units");
    oo_search_start(search);
    if (s->positions[2].code != 0xE7FF) {
        do {
            const oo_position *const at = &s->positions[k];
            int16_t found[2];
            int32_t end, m;
            if (oo_lunt_find(s->voice, &s->positions[k], found)) {
                OO_COVER("synth_select_units/rule");
                oo_search_add(search, s->voice, (int32_t)rd32le(s->voice->lcnd + 4 * (ptrdiff_t)(uint16_t)found[0]),
                              s->positions, k, oo_add32(s->f61AAC, 3));
                k = oo_add32(k, (uint16_t)found[1]);
            } else {
                oo_search_no_rule(search, &s->positions[k]);
                k = oo_add32(k, 1);
            }
            /* between 2 and the last position + 3 */
            m = k > 2 ? k : 2;
            end = oo_add32(s->f61AAC, 3);
            if (m >= end) {
                OO_COVER("synth_select_units/end");
                k = end;
            } else if (k <= 2) {
                k = 2;
            }
            /* keep the 10 cheapest every 10 steps, and after a position of
             * kind 1, 2 or 10 (read after the step, which may set it) from
             * the third step on */
            if (++steps >= 10 || (steps > 2 && (at->kind == 1 || at->kind == 2 || at->kind == 10))) {
                OO_COVER("synth_select_units/keep");
                steps = 0;
                oo_search_keep(search, 10);
            }
        } while (s->positions[k].code != 0xE7FF);
    }
    path = oo_search_path(oo_search_keep(search, 1));
    oo_search_apply(s->voice, path, &s->positions[1]);
    oo_search_free_list(path);
    return oo_search_end(search);
}
