/*
 * mm-naive.c - The fastest, least memory-efficient malloc package.
 *
 * In this naive approach, a block is allocated by simply incrementing
 * the brk pointer.  A block is pure payload. There are no headers or
 * footers.  Blocks are never coalesced or reused. Realloc is
 * implemented directly using mm_malloc and mm_free.
 *
 * Use seg free list to save free blocks.
 * Each free block has 16 bytes metadata, including header, footer, the prev pointer and the next pointer, 
 * while malloced block has 8 bytes, including header and footer.
 * 
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "memlib.h"
#include "mm.h"

/* single word (4) or double word (8) alignment */
#define ALIGNMENT 8

/* rounds up to the nearest multiple of ALIGNMENT */
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~0x7)

#define SIZE_T_SIZE (ALIGN(sizeof(size_t)))

#define WSIZE               4
#define DSIZE               8
#define uint                unsigned int
#define CHUNKSIZE           512
#define MAX(x, y)           ((x)>(y)? (x) : (y))
#define PACK(size, alloc)   ((size) | (alloc))
#define GET(p)              (*(uint *)(p))
#define PUT(p, val)         (*(uint *)(p) = (val))
#define GET_SIZE(p)         (GET(p) & (~0x7))
#define GET_ALLOC(p)        (GET(p) & (0x1))
#define HDRP(bp)            ((char *)(bp) - WSIZE)
#define FTRP(bp)            ((char *)(bp) + GET_SIZE(HDRP(bp)) - DSIZE)
#define PREV(bp)            ((char *)(bp) + GET_SIZE(HDRP(bp)) - 2 * DSIZE)
#define NEXT(bp)            ((char *)(bp) + GET_SIZE(HDRP(bp)) - 3 * WSIZE)
#define NEXT_P(bp)          ((char *)(bp) + GET_SIZE(HDRP(bp)))
#define PREV_P(bp)          ((char *)(bp) - GET_SIZE((char *)(bp) - DSIZE))
#define NEXT_BLKP(bp)       ((long)GET(NEXT(bp)))
#define PREV_BLKP(bp)       ((long)GET(PREV(bp)))

void *list_head;
void *free_list[15];

static const size_t size_classes[15] = {
  16, 32, 64, 128, 256, 512, 1024,
  2048, 4096, 8192, 16384, 32768, 65536,
  131072, (size_t)-1
};

void * extend_heap(size_t);
void * coalesce(void *);
void insert_blk(void *);
void * find_fit(size_t);
void delete_blk(void *);
void place(void *, size_t);
void put_header_p(void *);
void put_footer_p(void *);
void * get_free_list(size_t);
int get_free_type(size_t);
void update_free_list(void *);
void mm_check();

/*
 * mm_init - initialize the malloc package.
 */
int mm_init(void) {
  if ((list_head = mem_sbrk(4 * WSIZE)) == (void *) -1) {
    return -1;
  }

  // 16 bits metadata
  PUT(list_head, PACK(0, 1));
  PUT(list_head + (1 * WSIZE), PACK(DSIZE, 1));
  PUT(list_head + (2 * WSIZE), PACK(DSIZE, 1));
  PUT(list_head + (3 * WSIZE), PACK(0, 1));

  list_head += DSIZE;
  for (int i = 0; i < 15; i++)
    free_list[i] = NULL;

  if (extend_heap(CHUNKSIZE) == NULL) {
    return -1;
  }

  return 0;
}

void *extend_heap(size_t words) { // words of WSIZE
    char *bp;
    size_t size = words;
    
    if ((long)(bp = mem_sbrk(size)) == -1)
    return NULL;
    
    PUT(HDRP(bp), PACK(size, 0));
    PUT(FTRP(bp), PACK(size, 0));
    PUT(HDRP(NEXT_P(bp)), PACK(0, 1));
    
    return coalesce(bp);
}

void *coalesce(void *bp) {
    size_t prev_alloc = GET_ALLOC(HDRP(PREV_P(bp)));
  size_t next_alloc = GET_ALLOC(HDRP(NEXT_P(bp)));
  size_t size = GET_SIZE(HDRP(bp));
  
  if (prev_alloc && next_alloc) {
      insert_blk(bp);
      return bp;
    } else if (prev_alloc && !next_alloc) {
        void *next_bp = NEXT_P(bp);
        delete_blk(next_bp);

        size += GET_SIZE(HDRP(next_bp));
        PUT(HDRP(bp), PACK(size, 0));
        PUT(FTRP(bp), PACK(size, 0));
        
        insert_blk(bp);
        return bp;
    } else if (!prev_alloc && next_alloc) {
        void *prev_bp = PREV_P(bp);
        delete_blk(prev_bp);
        
        size += GET_SIZE(HDRP(prev_bp));
        PUT(FTRP(bp), PACK(size, 0));
        PUT(HDRP(prev_bp), PACK(size, 0));
        
        bp = prev_bp;
        insert_blk(bp);
        return bp;
    } else {
        void *prev_bp = PREV_P(bp);
        void *next_bp = NEXT_P(bp);
        delete_blk(prev_bp);
        delete_blk(next_bp);
        
        size += GET_SIZE(HDRP(prev_bp)) + GET_SIZE(FTRP(next_bp));
        PUT(FTRP(next_bp), PACK(size, 0));
        PUT(HDRP(prev_bp), PACK(size, 0));
        
        bp = prev_bp;
        insert_blk(bp);
        return bp;
    }
}

void insert_blk(void *bp) {
  size_t size = GET_SIZE(HDRP(bp));
  void *free_listp = get_free_list(size);

  if (free_list[get_free_type(size)] != free_listp) {
    printf("error\n");
    exit(0);
  }

  if (free_listp == NULL) {
    update_free_list(bp);
    PUT(PREV(bp), 0);
    PUT(NEXT(bp), 0);
  } else if (bp < free_listp) {
    PUT(PREV(bp), 0);
    PUT(NEXT(bp), (long)free_listp - (long)list_head);
    put_footer_p(bp);
    update_free_list(bp);
  } else {
    void *next_bp;
    for (next_bp = free_listp; NEXT_BLKP(next_bp) != 0; next_bp = (char *)list_head + NEXT_BLKP(next_bp)) {
      if (NEXT_BLKP(next_bp) > (long)bp - (long)list_head) {
        break;
      }
    }
    PUT(PREV(bp), (long)next_bp - (long)list_head);
    PUT(NEXT(bp), NEXT_BLKP(next_bp));
    put_header_p(bp);
    put_footer_p(bp);
  }
}

void delete_blk(void *bp) {
  size_t size = GET_SIZE(HDRP(bp));
  void *free_listp = get_free_list(size);

  if (free_list[get_free_type(size)] != free_listp) {
    printf("error\n");
    exit(0);
  }

  if (free_listp == bp) {
    if (NEXT_BLKP(bp) != 0) {
      update_free_list(list_head + NEXT_BLKP(bp));
    } else {
      for (int i = 0; i < 15; i++) {
      if (size <= size_classes[i]) {
          free_list[i] = NULL;
          break;
      }
      }
    }
  } else {
    long prev = PREV_BLKP(bp);
    long next = NEXT_BLKP(bp);

    if (!prev) {
      printf("prev error\n");
      printf("to delete: %p\n", bp);
      mm_check();
      exit(0);
    }

    PUT(NEXT(list_head + prev), next);
    if (next != 0) {
      PUT(PREV(list_head + next), prev);
    }
  }
}

/*
 * mm_malloc - Allocate a block by incrementing the brk pointer.
 *     Always allocate a block whose size is a multiple of the alignment.
 */
void *mm_malloc(size_t size) {
  size_t aligned_size;
  size_t extendsize;
  void* bp;
  if (size <= 0)
    return NULL;
  if (size <= DSIZE) {
    aligned_size = 2 * DSIZE; // one for size, one for metadata
  } else {
    aligned_size = DSIZE * ((size + 2 * DSIZE - 1) / DSIZE);
  }
  if ((bp = find_fit(aligned_size)) != NULL) {
    place(bp, aligned_size);
    return bp;
  }
  extendsize = MAX(aligned_size, CHUNKSIZE);
  if ((bp = extend_heap(extendsize)) == NULL)
    return NULL;
  place(bp, aligned_size);
  return bp;
}

void *find_fit(size_t aligned_size) {
  void *bp = NULL;
  void *best_bp = NULL;
  int split = __INT32_MAX__;

  for (int i = get_free_type(aligned_size); i < 15; i++) {
    void *free_listp = free_list[i];

    for (bp = free_listp; bp != list_head && bp != NULL; bp = (char *)list_head + NEXT_BLKP(bp)) {
      if (aligned_size <= GET_SIZE(HDRP(bp))) {
        int diff = GET_SIZE(HDRP(bp)) - aligned_size;
        if (best_bp == NULL || split > diff) {
          best_bp = bp;
          split = diff;
        }
      }
    }

    if (best_bp != NULL) {
      return best_bp;
    }
  }

  return best_bp;
}


void place(void *bp, size_t aligned_size) {
  size_t csize = GET_SIZE(HDRP(bp));

  if ((csize - aligned_size) >= (2 * DSIZE)) {
    delete_blk(bp);

    PUT(HDRP(bp), PACK(aligned_size, 1));
    PUT(FTRP(bp), PACK(aligned_size, 1));

    void *next_bp = NEXT_P(bp);
    PUT(HDRP(next_bp), PACK(csize - aligned_size, 0));
    PUT(FTRP(next_bp), PACK(csize - aligned_size, 0));

    insert_blk(next_bp);
  } else {
    delete_blk(bp);

    PUT(HDRP(bp), PACK(csize, 1));
    PUT(FTRP(bp), PACK(csize, 1));
  }
}

/*
 * mm_free - Freeing a block does nothing.
 */
void mm_free(void* bp) {
  size_t size = GET_SIZE(HDRP(bp));
  PUT(HDRP(bp), PACK(size, 0));
  PUT(FTRP(bp), PACK(size, 0));
  coalesce(bp);
}

/*
 * mm_realloc - Implemented simply in terms of mm_malloc and mm_free
 */
void *mm_realloc(void *bp, size_t size) {
  void *old_ptr = bp;
  void *new_ptr;
  size_t old_size;
  size_t aligned_size;
  size_t copy_size;

  if (bp == NULL)
    return mm_malloc(size);

  if (size <= 0) {
    mm_free(bp);
    return NULL;
  }

  old_size = GET_SIZE(HDRP(old_ptr));
  copy_size = old_size - 8;

  if (size <= DSIZE)
    aligned_size = 2 * DSIZE;
  else
    aligned_size = DSIZE * ((size + 2 * DSIZE - 1) / DSIZE);

  if (size <= copy_size) {
    size_t current_size = old_size;

    if ((current_size - aligned_size) >= (2 * DSIZE)) {
      PUT(HDRP(bp), PACK(aligned_size, 1));
      PUT(FTRP(bp), PACK(aligned_size, 1));

      void *next_bp = NEXT_P(bp);
      PUT(HDRP(next_bp), PACK(current_size - aligned_size, 0));
      PUT(FTRP(next_bp), PACK(current_size - aligned_size, 0));
      coalesce(next_bp);
    }
    return bp;
  }

  void *next_bp = NEXT_P(bp);

  if (!GET_ALLOC(HDRP(next_bp))) {
    size_t next_size = GET_SIZE(HDRP(next_bp));
    size_t total_size = next_size + old_size;

    if (total_size >= aligned_size) {
      size_t current_size = total_size;

      if ((current_size - aligned_size) >= (2 * DSIZE)) {
        delete_blk(next_bp);
        PUT(HDRP(bp), PACK(aligned_size, 1));
        PUT(FTRP(bp), PACK(aligned_size, 1));

        void *split_bp = NEXT_P(bp);
        PUT(HDRP(split_bp), PACK(current_size - aligned_size, 0));
        PUT(FTRP(split_bp), PACK(current_size - aligned_size, 0));
        coalesce(split_bp);
      } else {
        delete_blk(next_bp);
        PUT(HDRP(bp), PACK(current_size, 1));
        PUT(FTRP(bp), PACK(current_size, 1));
      }
      return bp;
    }
  }

  new_ptr = mm_malloc(aligned_size);
  if (new_ptr == NULL)
    return NULL;

  memcpy(new_ptr, old_ptr, copy_size);
  mm_free(old_ptr);

  return new_ptr;
}

void put_header_p(void *ptr) {
  long prev_p = PREV_BLKP(ptr);
  if (prev_p != 0) {
    PUT(NEXT(list_head + prev_p), (long)ptr - (long)list_head);
  } else {
    update_free_list(ptr);
  }
}

void put_footer_p(void *ptr) {
  long next_p = NEXT_BLKP(ptr);
  if (next_p != 0) {
    PUT(PREV(list_head + next_p), (long)ptr - (long)list_head);
  }
}

void *get_free_list(size_t size) {
  for (int i = 0; i < 15; i++) {
    if (size <= size_classes[i]) {
      return free_list[i];
    }
  }
  return NULL;
}

int get_free_type(size_t size) {
  for (int i = 0; i < 15; i++) {
    if (size <= size_classes[i]) {
      return i;
    }
  }
  return 14;
}

void update_free_list(void *ptr) {
  size_t size = GET_SIZE(HDRP(ptr));
  for (int i = 0; i < 15; i++) {
    if (size <= size_classes[i]) {
      free_list[i] = ptr;
      break;
    }
  }
}

void mm_check() {
  printf("all list:\n");
  for (void *bp = list_head; GET_SIZE(HDRP(bp)) != 0; bp = NEXT_P(bp)) {
    printf("size: %x, allocate: %d, position: %p, prev: %p\n",
           GET_SIZE(HDRP(bp)), GET_ALLOC(FTRP(bp)), bp, PREV_P(bp));
  }
  printf("\n");

  int error = 0;
  for (int i = 0; i < 15; i++) {
    void *free_listp = free_list[i];
    if (free_listp == NULL) continue;

    printf("\nfree list: %p\n\n", free_listp);
    printf("free block %d:\n", i);
    for (void *bp = free_listp; bp != list_head && bp != NULL; bp = (char *)list_head + NEXT_BLKP(bp)) {
      printf("size: %x, allocate: %d, position: %p\n", GET_SIZE(HDRP(bp)), GET_ALLOC(FTRP(bp)), bp);
      if (bp == (char *)list_head + NEXT_BLKP(bp)) {
        printf("error\n");
        error = 1;
        break;
      }
    }
  }

  if (error) exit(0);

  printf("mm check end\n\n");
}
