// implement a simple ckalloc/free that adds ckhdr_t to the 
// allocation.
#include "rpi.h"
#include "ckalloc.h"
#include "kr-malloc.h"
#include "crc.h"

unsigned ck_verbose_p = 0;

// should hold all allocated blocks
static hdr_t *alloc_list; 
static hdr_t *free_list;

int mem_check(hdr_t *block, int *offset) {
    assert(block->checksum == our_crc32(block, sizeof(hdr_t) - REDZONE_NBYTES - 4));
    for (uint8_t *to_check = block->rz1; to_check < &block->rz1[REDZONE_NBYTES]; to_check++) {
	if (*to_check != REDZONE_VAL) {
	   *offset = (int) (to_check - (uint8_t *) ck_data_start(block)); 
	   ck_error(block, "%s block %u [%p] corrupted at offset %d\n", block->state == FREED ? "Freed" : "Allocated", block->block_id, ck_data_start(block), *offset);
	   return 1;
	}
    }
    if (block->state == FREED) {
    	for (uint8_t *to_check = (uint8_t *) ck_data_start(block); to_check < (uint8_t *) ck_data_end(block); to_check++) {
            if (*to_check != REDZONE_VAL) {
		*offset = (int) (to_check - (uint8_t *) ck_data_start(block));
	    	ck_error(block, "%s block %u [%p] corrupted at offset %d\n", block->state == FREED ? "Freed" : "Allocated", block->block_id, ck_data_start(block), *offset);
                return 1;
            }
        }
    }
    for (uint8_t *to_check = (uint8_t *) ck_data_end(block); to_check < (uint8_t *) ck_data_end(block) + REDZONE_NBYTES; to_check++) {
        if (*to_check != REDZONE_VAL) {
	    *offset = (int) (to_check - (uint8_t *) ck_data_start(block));
	    ck_error(block, "%s block %u [%p] corrupted at offset %d\n", block->state == FREED ? "Freed" : "Allocated", block->block_id, ck_data_start(block), *offset);
            return 1;
        }
    }
    return 0;
}

unsigned check_list(unsigned *n_result, hdr_t *block_list, int free) {
    uint32_t num_blocks = *n_result;
    uint32_t nerrors = 0;
    int offset = 0;
    for (hdr_t *curr_block = block_list; curr_block; curr_block = ck_next_hdr(curr_block)) {
	if (mem_check(curr_block, &offset)) {
	    if (offset < 0) {
	    	//trace("Modified left redzone\n");
	    } else if (offset < curr_block->nbytes_alloc) {
	    	trace("\tWrote block after free!\n");
	    } else {
	    	//trace("Modified right redzone\n");
	    }
	    nerrors++;
	}
	num_blocks++;
    }
    *n_result = num_blocks;
    return nerrors;
}

// integrity check the allocated / freed blocks in the heap
int ck_heap_errors(void) {
    trace("going to check heap\n");

    unsigned nblks = 0;

    unsigned nerrors = check_list(&nblks, alloc_list,0)
                     + check_list(&nblks, free_list, 1);

    if(nerrors)
        trace("checked %d blocks, detected %d errors\n", nblks, nerrors);
    else
        trace("SUCCESS: checked %d blocks, detected no errors\n", nblks);
    return nerrors;
}

// returns pointer to the first allocated header block.
hdr_t *ck_first_alloc(void) {
    return alloc_list;
}

// return header associated with <ptr> if one exists.
hdr_t *ck_ptr_is_alloced(void *ptr) {
    for(hdr_t *h = ck_first_alloc(); h; h = ck_next_hdr(h))
        if(ck_ptr_in_block(h,ptr)) 
            return h;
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
	    prev->checksum = our_crc32(prev, sizeof(hdr_t) - REDZONE_NBYTES - 4);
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
    int offset = 0;
    if (mem_check(h, &offset)) {
    	ck_error(h, "corrupted block %u \n", h->block_id);
	clean_reboot();
    }
    h->state = FREED;
    memset(ck_data_start(h), REDZONE_VAL, h->nbytes_alloc);

    // just remove from the allocated list.
    list_remove(&alloc_list, h);

    assert(!ck_ptr_is_alloced(addr));

    h->next = free_list;
    h->checksum = our_crc32(h, sizeof(hdr_t) - REDZONE_NBYTES - 4);
    free_list = h;
}


// interpose on kr_malloc allocations and
//  1. allocate enough space for a header and fill it in.
//  2. add the allocated block to  the allocated list.
void *(ckalloc)(uint32_t nbytes, src_loc_t l) {
    static unsigned block_id=1;

    hdr_t *h = kr_malloc(nbytes + sizeof *h + REDZONE_NBYTES);

    memset(h, 0, sizeof *h);
    h->nbytes_alloc = nbytes;
    h->state = ALLOCED;
    h->alloc_loc = l;
    h->block_id = block_id++;
    memset(h->rz1, REDZONE_VAL, REDZONE_NBYTES);
    memset(ck_data_end(h), REDZONE_VAL, REDZONE_NBYTES);
    int offset = 0;

    h->checksum = our_crc32(h, sizeof(hdr_t) - REDZONE_NBYTES - 4);
    assert(!mem_check(h, &offset));

    // set addr;
    void *addr = ck_data_start(h);
    
    assert(!ck_ptr_is_alloced(addr));

    h->next = ck_first_alloc();
    alloc_list = h; 
    
    h->checksum = our_crc32(h, sizeof(hdr_t) - REDZONE_NBYTES - 4);

    assert(ck_ptr_is_alloced(addr));
    if(ck_verbose_p)
        loc_debug(l, "successful alloc of %p\n", addr);
    return addr;
}
