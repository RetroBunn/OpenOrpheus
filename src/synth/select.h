/*
 * select.h - unit selection for the natural voices: the search that picks
 * the recorded units for an utterance's positions, and the tree it keeps
 * its paths in. Decompiled from A3s.dll 3.06.
 *
 * The tree is one object for the whole engine (A3s.dll 0x2347FA80,
 * oo_global_tree): its functions take no channel, so two channels must not
 * prepare utterances at once. Its nodes and the links that list a node's
 * children are kept in growable arrays with rings of free indices, both
 * growing a thousand at a time.
 */
#ifndef OO_SYNTH_SELECT_H
#define OO_SYNTH_SELECT_H

#include <stdint.h>

#include "common/buffer.h"
#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A link in a node's list of children (12 bytes). */
typedef struct oo_tree_link {
    int32_t node; /* +0x0  the child */
    int32_t next; /* +0x4 */
    int32_t prev; /* +0x8 */
} oo_tree_link;

/* A node (32 bytes): one step of a path, the candidate it takes for the
 * positions it covers and what that costs, its parent and its children. */
typedef struct oo_tree_node {
    uint32_t cost;  /* +0x00  the path's cost up to here, its own included; 0 at first */
    int32_t target; /* +0x04  its candidate against the positions it covers */
    int32_t before; /* +0x08  against the two positions before */
    int32_t after;  /* +0x0C  against the two after */
    int32_t join;   /* +0x10  its join with the parent's candidate */
    int32_t cand;   /* +0x14  its candidate (a UHDR record), -1 for none */
    int32_t parent; /* +0x18  -1 for none */
    int32_t first;  /* +0x1C  its first child's link, -1 for none */
} oo_tree_node;

/* The tree (0x38 bytes on x86). */
typedef struct oo_tree {
    oo_buffer *link_buf;      /* +0x00  holds links */
    oo_buffer *node_buf;      /* +0x04  holds nodes */
    oo_buffer *link_free_buf; /* +0x08 */
    uint32_t *link_free;      /* +0x0C  a ring of free links */
    oo_buffer *node_free_buf; /* +0x10 */
    uint32_t *node_free;      /* +0x14  a ring of free nodes */
    uint32_t link_put;        /* +0x18  where a freed link goes in its ring */
    uint32_t link_take;       /* +0x1C  where the next link is taken from */
    uint32_t link_cap;        /* +0x20  links there is room for */
    uint32_t node_put;        /* +0x24 */
    uint32_t node_take;       /* +0x28 */
    uint32_t node_cap;        /* +0x2C */
    oo_tree_link *links;      /* +0x30 */
    oo_tree_node *nodes;      /* +0x34 */
} oo_tree;

/* The tree as the engine is loaded: no buffers or arrays. (0x234203F0) */
void oo_tree_construct(oo_tree *t);

/* An empty tree with room for 1000 nodes and links; 0, the tree freed,
 * when memory runs out. Frees what it had first. (0x23420780) */
int32_t oo_tree_init(oo_tree *t);

/* Free the tree's arrays. (0x23420610) */
void oo_tree_free(oo_tree *t);

/* The functions on the engine's tree (oo_global_tree), all __cdecl:
 *
 * A new link after link `after` (none: a link of its own), its index.
 * (0x23421150) */
int32_t oo_tree_link_after(int32_t after);

/* Link i out of its list and freed. (0x234211C0) */
void oo_tree_link_remove(int32_t i);

/* A new child of `parent` (none: a root), its index; its link goes after
 * the parent's first. (0x23421220) */
int32_t oo_tree_add_child(int32_t parent);

/* Free a node, out of its parent's list, with its first child, that
 * child's first child and so on down; the other children stay, as in the
 * original. (0x23421290) */
void oo_tree_delete(int32_t node);

/* Free a node without children and the ancestors left with none: from
 * the highest that has only this line below it. Returns that ancestor,
 * or -1 when the node has children. (0x23421390) */
int32_t oo_tree_prune(int32_t node);

/* The search, on the engine's tree. A candidate is one of the voice's UHDR
 * records (a count of segments and the first); a position's rule (LUNT)
 * gives an entry in LCND, which lists its candidates. Each step adds, for
 * every candidate and every path's end, the candidate's cost against the
 * positions (target, and the two positions before and after with the
 * segments around it) and its join with the end's candidate, keeping at
 * most 20 new ends. All __cdecl.
 *
 * A new tree with only its root, the one end. 0 when out of memory.
 * (0x2341F740) */
int32_t oo_search_start(oo_search *s);

/* Free the tree; returns 1. (0x2341F7C0) */
int32_t oo_search_end(oo_search *s);

/* Candidates for positions[k] on, from LCND entry `entry`, after every
 * path's end; the new ends, at most 20 (0 when out of memory). Positions
 * past `last` count as positions[last]. (0x2341FDD0) */
int32_t oo_search_add(oo_search *s, const oo_voice_header *v, int32_t entry, oo_position *positions, int32_t k,
                      int32_t last);

/* A position without a rule: every end gets a child with no candidate,
 * and the position the default join and kind. (0x2341FB10) */
int32_t oo_search_no_rule(oo_search *s, oo_position *p);

/* Keep the `keep` cheapest ends, best first, pruning the rest; the best
 * end's node, or -1 when out of memory. (0x2341FBF0) */
int32_t oo_search_keep(oo_search *s, uint32_t keep);

/* A list of links to the nodes from the root to `node`; its first link,
 * or -1 when out of memory. (0x2341F8A0) */
int32_t oo_search_path(int32_t node);

/* Write a path's choices into the positions from p on: each node's
 * candidate's segments, one position each, with the node's costs; a node
 * without one, one position of -1s. (0x2341F970) */
void oo_search_apply(const oo_voice_header *v, int32_t path, oo_position *p);

/* Free a list of links; returns -1. (0x2341FAE0) */
int32_t oo_search_free_list(int32_t link);

/* The natural voices' unit selection for an utterance's positions, from
 * positions[2] to the boundary: each position's rule (LUNT) gives an LCND
 * entry and the search takes a step, or one without a rule; the cheapest
 * path's segments go into the positions from positions[1]. Returns 1.
 * (__thiscall, 0x2340E110) */
int32_t oo_synth_select_units(oo_synth *s);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_SELECT_H */
