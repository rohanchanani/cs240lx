// implement a simple ckalloc/free that adds ckhdr_t to the 
// allocation.
#include "rpi.h"
#include "ckalloc.h"

unsigned ck_verbose_p = 0;

// ckalloc.c
static alloc_t alloc_fn = kmalloc;
static free_t free_fn = 0;
    
void ckalloc_init(alloc_t allocfn, free_t freefn) {
    assert(allocfn);
    alloc_fn = allocfn;
    free_fn = freefn;
}

// should hold all allocated blocks
static hdr_t *alloc_list;
static hdr_t *free_list; 

// returns pointer to the first allocated header block.
hdr_t *ck_first_alloc(void) {
    return alloc_list;
}

hdr_t *ck_first_free(void) {
    return free_list;
}

// return header associated with <ptr> if one exists.
hdr_t *ck_ptr_is_alloced(void *ptr) {
    for(hdr_t *h = ck_first_alloc(); h; h = ck_next_hdr(h))
        if(ck_ptr_in_block(h,ptr)) 
            return h;
    return 0;
}

int ck_can_contain_ptr(hdr_t *h, void *ptr) {
    return ptr >= (void *) h && ptr < ck_data_end(h) + REDZONE_NBYTES;
}

hdr_t *ck_get_containing_blk(void *ptr) {
    for(hdr_t *h = ck_first_alloc(); h; h = ck_next_hdr(h)) {
        if(ck_can_contain_ptr(h, ptr)) {
            return h;
        }
    }
    for (hdr_t *h = ck_first_free(); h; h = ck_next_hdr(h)) {
        if(ck_can_contain_ptr(h, ptr)) {
            return h;
        }
    }
    return 0;
}


/***********************************************************************
 * implement the rest
 */

// is <ptr> inside <h>'s data block?
unsigned ck_ptr_in_block(hdr_t *h, void *ptr) {
    if(h->state != ALLOCED) {
        panic("should only have allocated blocks: sdtate=%d\n", h->state);
        return 0;
    }

    // use ck_data_start/_end 

    
    return ptr >= ck_data_start(h) && ptr < ck_data_end(h); 
}

static void list_remove(hdr_t **l, hdr_t *h) {
    assert(l);
    hdr_t *prev = *l;

    if(prev == h) {
        *l = h->next;
        return;
    }

    hdr_t *p;
    while((p = ck_next_hdr(prev))) {
        if(p == h) {
            prev->next = p->next;
            return;
        }
        prev = p;
    }
    panic("did not find %p in list\n", h);
}

// free a block allocated with <ckalloc>
void (ckfree)(void *addr, src_loc_t l) {
    hdr_t *h = ck_ptr_is_alloced(addr);
    if(!h)
        loc_panic(l, "freeing bogus pointer: %p\n", addr);

    // allocated block starts right after the header.

    void *blk_start = ck_data_start(h);
    if(blk_start != addr)
        loc_panic(l, "not freeing using start pointer: have %p, need %p\n",
            addr, blk_start);

    if(h->state != ALLOCED)
        loc_panic(l, "freeing unallocated memory: state=%d\n", h->state);
    if(ck_verbose_p)
        loc_debug(l, "freeing %p\n", addr);

    assert(ck_ptr_is_alloced(addr));
    h->state = FREED;

    // just remove from the allocated list.
    list_remove(&alloc_list, h);
    h->next = free_list;
    free_list = h;

    assert(!ck_ptr_is_alloced(addr));
    if (free_fn)
        free_fn(h);
}


// interpose on kr_malloc allocations and
//  1. allocate enough space for a header and fill it in.
//  2. add the allocated block to  the allocated list.
void *(ckalloc)(uint32_t nbytes, src_loc_t l) {
    static unsigned block_id=1;

    hdr_t *h = alloc_fn(nbytes + sizeof *h);

    memset(h, 0, sizeof *h);
    h->nbytes_alloc = nbytes;
    h->state = ALLOCED;
    h->alloc_loc = l;
    h->block_id = block_id++;

    // set addr;
    void *addr = ck_data_start(h);
    
    assert(!ck_ptr_is_alloced(addr));

    h->next = ck_first_alloc();
    alloc_list = h; 

    assert(ck_ptr_is_alloced(addr));
    if(ck_verbose_p)
        loc_debug(l, "successful alloc of %p\n", addr);
    return addr;
}
