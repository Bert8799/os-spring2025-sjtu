/*
 * mm-naive.c - The fastest, least memory-efficient malloc package.
 *
 * In this naive approach, a block is allocated by simply incrementing
 * the brk pointer.  A block is pure payload. There are no headers or
 * footers.  Blocks are never coalesced or reused. Realloc is
 * implemented directly using mm_malloc and mm_free.
 *
 * NOTE TO STUDENTS: Replace this header comment with your own header
 * comment that gives a high level description of your solution.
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
#define CHUNKSIZE           (1<<12) // 4K
#define MAX(x, y)           ((x)>(y)? (x) : (y))
#define PACK(size, alloc)   ((size) | (alloc))
#define GET(p)              (*(uint *)(p))
#define PUT(p, val)         (*(uint *)(p) = (val))
#define UNPACK_SIZE(p)      (GET(p) & (~0x7))
#define UNPACK_ALLOC(p)     (GET(p) & (0x1))
#define HDRP(bp)            ((char *)(bp) - WSIZE)
#define GET_BLK_SIZE(bp)    (UNPACK_SIZE(HDRP(bp)))
#define GET_BLK_ALLOC(bp)   (UNPACK_ALLOC(HDRP(bp)))
#define FTRP(bp)            ((char *)(bp) + GET_BLK_SIZE(bp) - DSIZE)
#define NEXT_BLKP(bp)       ((char *)(bp) + GET_BLK_SIZE(bp))
#define PREV_BLKP(bp)       ((char *)(bp) - UNPACK_SIZE(HDRP(bp) - WSIZE))
#define SET_BOUNDARY(bp, size, alloc)    do {PUT(HDRP(bp), PACK(size, alloc)); PUT(FTRP(bp), PACK(size, alloc));} while (0)
#define LAST_FTR            (mem_heap_hi()+1-2*WSIZE)

void * list_head;
static void * find_fit(size_t);
static void * coalesce(void *);
static void * extend_heap(size_t);
static void * place(void *, size_t);

/*
 * mm_init - initialize the malloc package.
 */
int mm_init(void)
{
    void *heap_start;

    /* 申请 4 * WSIZE 字节（16B）：padding(4) + prologue(header+footer=8) + epilogue(header=4) */
    if ((heap_start = mem_sbrk(4 * WSIZE)) == (void *)-1)
        return -1;

    /* 布局（低地址 -> 高地址）
       [ padding: 0 (4B) ] 
       [ prologue header (4B) | prologue footer (4B) ]  <-- prologue 总大小 DSIZE = 8
       [ epilogue header (4B) ]
    */

    PUT(heap_start, 0);                                 /* padding (4B) 用于对齐 */
    /* prologue：我们把 bp 指向 prologue 的 payload（即 heap_start + 2*WSIZE），用 SET_BOUNDARY 写 header+footer */
    SET_BOUNDARY((char *)heap_start + 2 * WSIZE, DSIZE, 1); 
    PUT((char *)heap_start + 3 * WSIZE, PACK(0, 1));    /* epilogue header (0 | alloc) */

    /* 让 list_head 指向 prologue 的 payload —— 常用于遍历时跳过 prologue */
    list_head = (char *)heap_start + 2 * WSIZE;

    /* 扩展堆以获得初始的空闲块（CHUNKSIZE 字节） */
    if (extend_heap(CHUNKSIZE) == NULL)
        return -1;

    return 0;
}

static void *extend_heap(size_t real_bytes)
{
    void *bp;

    // 申请 real_bytes 字节，返回新块的 payload 指针（bp）
    if ((bp = mem_sbrk(real_bytes)) == (void *)-1)
        return NULL;

    // 设置新空闲块的 header 和 footer（标记为未分配）
    SET_BOUNDARY(bp, real_bytes, 0);

    // 设置新块后面的 epilogue header（大小0，已分配），标记堆尾
    PUT(HDRP(NEXT_BLKP(bp)), PACK(0, 1));

    // 合并前后相邻的空闲块，防止内存碎片
    bp = coalesce(bp);

    return bp;
}

static void * coalesce(void * bp)
{
    size_t prev_alloc_status = GET_BLK_ALLOC(PREV_BLKP(bp));  // 0-free, 1-alloced
    size_t prev_size         = GET_BLK_SIZE(PREV_BLKP(bp));
    size_t next_alloc_status = GET_BLK_ALLOC(NEXT_BLKP(bp));
    size_t next_size         = GET_BLK_SIZE(NEXT_BLKP(bp));
    size_t curr_size         = GET_BLK_SIZE(bp);

    if (prev_alloc_status && next_alloc_status){
        // 前后都已分配，不合并
        return bp;
    }
    else if (!prev_alloc_status && next_alloc_status){
        // 前空闲，后已分配，合并前后两块
        size_t new_size = curr_size + prev_size;
        SET_BOUNDARY(PREV_BLKP(bp), new_size, 0);
        bp = PREV_BLKP(bp);
    }
    else if (prev_alloc_status && !next_alloc_status){
        // 前已分配，后空闲，合并当前和后面两块
        size_t new_size = curr_size + next_size;
        SET_BOUNDARY(bp, new_size, 0);
    }
    else {
        // 前后都空闲，三块合并
        size_t new_size = curr_size + prev_size + next_size;
        SET_BOUNDARY(PREV_BLKP(bp), new_size, 0);
        bp = PREV_BLKP(bp);
    }
    return bp;
}


/*
 * mm_malloc - Allocate a block by incrementing the brk pointer.
 *     Always allocate a block whose size is a multiple of the alignment.
 */
void *mm_malloc(size_t size)
{
    void *bp;
    size_t aligned_size, extend_size;

    if (size == 0) 
        return NULL;

    // ALIGN 宏负责按 8 字节对齐，额外加 DSIZE 代表 header + footer 大小
    aligned_size = ALIGN(size) + DSIZE;  // 计算实际申请块大小（包括头尾）
    extend_size = aligned_size;

    // 在空闲链表（或隐式链表）中寻找合适大小的空闲块
    if ((bp = find_fit(aligned_size)) != NULL) {
        // 找到合适块后，分配该块（可能拆分）
        return place(bp, aligned_size);
    }

    // 找不到合适空闲块，向堆扩展
    if ((bp = extend_heap(extend_size)) == NULL) 
        return NULL;

    // 新扩展的块分配
    return place(bp, aligned_size);
}

static void *find_fit(size_t size)
{
    // 从 prologue payload 开始遍历堆中每个块
    for (void *tmp = list_head; GET_BLK_SIZE(tmp) > 0; tmp = NEXT_BLKP(tmp)) 
    {
        // 检查块是否空闲且大小满足需求
        if (!GET_BLK_ALLOC(tmp) && (GET_BLK_SIZE(tmp) >= size)) 
            return tmp;  // 找到合适块，返回指向 payload 的指针
    }

    return NULL; // 没有合适块，返回 NULL
}

static void *place(void *bp, size_t size)
{
    size_t curr_size = GET_BLK_SIZE(bp);

    if (curr_size - size >= 2*DSIZE) {
        // 拆分块，分配前半部分
        SET_BOUNDARY(bp, size, 1);
        // 剩余空闲块在后半部分
        void *next_bp = NEXT_BLKP(bp);
        SET_BOUNDARY(next_bp, curr_size - size, 0);
        // 不用coalesce，因为新空闲块刚刚产生，前后块都不可能空闲
        return bp;
    } else {
        // 不拆分，直接整块分配
        SET_BOUNDARY(bp, curr_size, 1);
        return bp;
    }
}

/*
 * mm_free - Freeing a block does nothing.
 */
void mm_free(void *bp)
{
    SET_BOUNDARY(bp, GET_BLK_SIZE(bp), 0);
    coalesce(bp);
}

/*
 * mm_realloc - Implemented simply in terms of mm_malloc and mm_free
 */
void *mm_realloc(void *bp, size_t req_size)
{
    // 如果原指针为空，相当于 malloc
    if (bp == NULL) 
        return mm_malloc(req_size);

    // 请求大小为0，相当于 free
    if (req_size == 0) {
        mm_free(bp);
        return NULL;
    }

    size_t req_size_aligned = ALIGN(req_size) + DSIZE;  // 对齐后加头尾
    size_t curr_size = GET_BLK_SIZE(bp);

    // 如果当前块已经够大，直接返回原指针
    if (req_size_aligned <= curr_size) 
        return bp;

    // 如果当前块是堆尾块，尝试扩展堆
    if (FTRP(bp) == LAST_FTR) {
        size_t extend_size = req_size_aligned - curr_size;
        if (extend_heap(extend_size) == NULL)  // 扩展失败返回 NULL
            return NULL;
        SET_BOUNDARY(bp, req_size_aligned, 1);
        return bp;
    }

    // 计算当前块和下一个块合并后的大小
    size_t next_alloc = GET_BLK_ALLOC(NEXT_BLKP(bp));
    size_t next_size = GET_BLK_SIZE(NEXT_BLKP(bp));
    size_t overall_size = curr_size + next_size;
    size_t leftover = overall_size - req_size_aligned;

    // 如果下一个块已分配或者合并后仍不足够大，需要分配新块
    if (next_alloc || (long)leftover < 0) {
        size_t copy_size = curr_size - DSIZE;  // 只复制 payload，不包括头尾
        void *newbp = mm_malloc(req_size);
        if (newbp == NULL) return NULL;        // malloc 失败返回 NULL
        memcpy(newbp, bp, copy_size);
        mm_free(bp);
        return newbp;
    }

    // 下一个块空闲且合并后大小够大，可以合并调整块大小
    if (leftover >= 2 * DSIZE) {
        SET_BOUNDARY(bp, req_size_aligned, 1);
        SET_BOUNDARY(NEXT_BLKP(bp), leftover, 0);
        coalesce(NEXT_BLKP(bp));  // 重新合并后续空闲块
    } else {
        // 不足以拆分，整个合并块都分配出去
        SET_BOUNDARY(bp, overall_size, 1);
    }
    return bp;
}

