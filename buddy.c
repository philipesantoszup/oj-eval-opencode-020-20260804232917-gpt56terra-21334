#include "buddy.h"

#include <stdint.h>
#include <stdlib.h>

#define PAGE_SIZE 4096UL
#define MAX_RANK 16

static unsigned char *page_state;
static unsigned char *allocation_head;
static int *next_free;
static int *prev_free;
static int free_head[MAX_RANK + 1];
static void *pool_start;
static int page_count;

static int pages_for_rank(int rank) {
    return 1 << (rank - 1);
}

static void reset_free_lists(void) {
    int rank;

    for (rank = 1; rank <= MAX_RANK; ++rank)
        free_head[rank] = -1;
}

static void add_free_block(int start, int rank) {
    int i;
    int pages = pages_for_rank(rank);

    for (i = start; i < start + pages; ++i)
        page_state[i] = (unsigned char)rank;

    prev_free[start] = -1;
    next_free[start] = free_head[rank];
    if (free_head[rank] != -1)
        prev_free[free_head[rank]] = start;
    free_head[rank] = start;
}

static void remove_free_block(int start, int rank) {
    int previous = prev_free[start];
    int next = next_free[start];

    if (previous == -1)
        free_head[rank] = next;
    else
        next_free[previous] = next;
    if (next != -1)
        prev_free[next] = previous;
}

static int address_to_page(void *p) {
    uintptr_t start;
    uintptr_t address;
    uintptr_t bytes;

    if (p == NULL || pool_start == NULL)
        return -1;
    start = (uintptr_t)pool_start;
    address = (uintptr_t)p;
    bytes = (uintptr_t)page_count * PAGE_SIZE;
    if (address < start || address - start >= bytes ||
        (address - start) % PAGE_SIZE != 0)
        return -1;
    return (int)((address - start) / PAGE_SIZE);
}

int init_page(void *p, int pgcount) {
    unsigned char *new_state;
    unsigned char *new_heads;
    int *new_next;
    int *new_prev;
    int start;
    int remaining;

    if (p == NULL || pgcount <= 0)
        return -EINVAL;

    new_state = malloc((size_t)pgcount * sizeof(*new_state));
    new_heads = calloc((size_t)pgcount, sizeof(*new_heads));
    new_next = malloc((size_t)pgcount * sizeof(*new_next));
    new_prev = malloc((size_t)pgcount * sizeof(*new_prev));
    if (new_state == NULL || new_heads == NULL || new_next == NULL ||
        new_prev == NULL) {
        free(new_state);
        free(new_heads);
        free(new_next);
        free(new_prev);
        return -ENOSPC;
    }

    free(page_state);
    free(allocation_head);
    free(next_free);
    free(prev_free);
    page_state = new_state;
    allocation_head = new_heads;
    next_free = new_next;
    prev_free = new_prev;
    pool_start = p;
    page_count = pgcount;
    reset_free_lists();

    /* Decompose a non-power-of-two pool into aligned buddy blocks. */
    start = 0;
    remaining = pgcount;
    while (remaining > 0) {
        int rank = MAX_RANK;
        int pages;

        while (rank > 1) {
            pages = pages_for_rank(rank);
            if (pages <= remaining && start % pages == 0)
                break;
            --rank;
        }
        pages = pages_for_rank(rank);
        add_free_block(start, rank);
        start += pages;
        remaining -= pages;
    }
    return OK;
}

void *alloc_pages(int rank) {
    int source_rank;
    int start;
    int i;
    int pages;

    if (rank < 1 || rank > MAX_RANK)
        return ERR_PTR(-EINVAL);
    for (source_rank = rank; source_rank <= MAX_RANK; ++source_rank) {
        if (free_head[source_rank] != -1)
            break;
    }
    if (source_rank > MAX_RANK)
        return ERR_PTR(-ENOSPC);

    start = free_head[source_rank];
    remove_free_block(start, source_rank);
    while (source_rank > rank) {
        int buddy;

        --source_rank;
        buddy = start + pages_for_rank(source_rank);
        add_free_block(buddy, source_rank);
    }
    pages = pages_for_rank(rank);
    for (i = start; i < start + pages; ++i)
        page_state[i] = (unsigned char)(MAX_RANK + rank);
    allocation_head[start] = 1;
    return (void *)((uintptr_t)pool_start + (uintptr_t)start * PAGE_SIZE);
}

int return_pages(void *p) {
    int start = address_to_page(p);
    int rank;
    int pages;
    int buddy;

    if (start < 0 || !allocation_head[start])
        return -EINVAL;
    rank = page_state[start] - MAX_RANK;
    pages = pages_for_rank(rank);
    if (start % pages != 0)
        return -EINVAL;

    allocation_head[start] = 0;

    while (rank < MAX_RANK) {
        buddy = start ^ pages;
        if (buddy >= page_count || page_state[buddy] != rank)
            break;
        remove_free_block(buddy, rank);
        if (buddy < start)
            start = buddy;
        ++rank;
        pages <<= 1;
    }
    add_free_block(start, rank);
    return OK;
}

int query_ranks(void *p) {
    int page = address_to_page(p);

    if (page < 0)
        return -EINVAL;
    if (page_state[page] > MAX_RANK)
        return page_state[page] - MAX_RANK;
    return page_state[page];
}

int query_page_counts(int rank) {
    int count = 0;
    int block;

    if (rank < 1 || rank > MAX_RANK)
        return -EINVAL;
    for (block = free_head[rank]; block != -1; block = next_free[block])
        ++count;
    return count;
}
