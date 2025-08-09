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
#include <stdint.h>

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
#define UNPACK_SIZE(p)      (GET(p) & (~0x7))
#define UNPACK_ALLOC(p)     (GET(p) & (0x1))
#define HDRP(bp)            ((char *)(bp) - WSIZE)
#define GET_BLK_SIZE(bp)    (UNPACK_SIZE(HDRP(bp)))
#define GET_BLK_ALLOC(bp)   (UNPACK_ALLOC(HDRP(bp)))
#define FTRP(bp)            ((char *)(bp) + GET_BLK_SIZE(bp) - DSIZE)
#define PREV(bp)            (FTRP(bp) - DSIZE) // prev pointer 的物理位置
#define NEXT(bp)            (FTRP(bp) - WSIZE) // next pointer 的物理位置
#define PREV_P(bp)          ((char *)(bp) - UNPACK_SIZE((char *)(bp) - DSIZE)) // 物理上的 prev bp 的绝对位置，要先查找上一块的footer
#define NEXT_P(bp)          ((char *)(bp) + GET_BLK_SIZE(bp))                      // 物理上的 next bp 的绝对位置
#define PREV_BLKP(bp)       ((long)GET(PREV(bp))) // 链表上的 prev bp 的相对位置，要加上 list_head
#define NEXT_BLKP(bp)       ((long)GET(NEXT(bp))) // 链表上的 next bp 的相对位置，要加上 list_head
#define SET_BOUNDARY(bp, size, alloc)    do {PUT(HDRP(bp), PACK(size, alloc)); PUT(FTRP(bp), PACK(size, alloc));} while (0)
#define LAST_FTR            (mem_heap_hi()+1-2*WSIZE)

void * list_head;
void * free_list[15];
static void * find_fit(size_t);
static void * coalesce(void *);
static void * extend_heap(size_t);
static void * place(void *, size_t);

static void put_header_p(void *);
static void put_footer_p(void *);
static void *get_free_list(size_t);
static void update_free_list(void *);
static void insert_blk(void *);
static void delete_blk(void *);
static int get_free_type(size_t);

#define DEBUG_MASK  ((uintptr_t)0xfffff)      // 保留最低 20 位
#define DEBUG_VALUE ((uintptr_t)0xff6b0)      // 目标的低 20 位
#define Q(bp, fmt, ...) \
    do { \
        if ((((uintptr_t)(bp)) & DEBUG_MASK) == DEBUG_VALUE) { \
            printf("[DEBUG] %s:%d in %s(): bp=%p size=%zu " fmt "\n", \
                   __FILE__, __LINE__, __func__, \
                   bp, GET_BLK_SIZE(bp), ##__VA_ARGS__); \
        } \
    } while (0)


int cnt = 0;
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

    PUT(heap_start, PACK(0, 1));                                 /* padding (4B) 用于对齐 */
    /* prologue：我们把 bp 指向 prologue 的 payload（即 heap_start + 2*WSIZE），用 SET_BOUNDARY 写 header+footer */
    PUT((char *)heap_start + 1 * WSIZE, PACK(DSIZE, 1));
    PUT((char *)heap_start + 2 * WSIZE, PACK(DSIZE, 1));
    PUT((char *)heap_start + 3 * WSIZE, PACK(0, 1));    /* epilogue header (0 | alloc) */

    /* 让 list_head 指向 prologue 的 payload —— 常用于遍历时跳过 prologue */
    list_head = (char *)heap_start + 2 * WSIZE;
    for (int i = 0 ; i < 15; i++)
        free_list[i] = NULL;
    //printf("=========init=========\n");
    /* 扩展堆以获得初始的空闲块（CHUNKSIZE 字节） */
    if (extend_heap(CHUNKSIZE) == NULL)
        return -1;
    //printf("init\n");
    //mm_check();
    return 0;
}

// words of WSIZE
static void *extend_heap(size_t words)
{
    void *bp;
    size_t size = words;

    // 申请 real_bytes 字节，返回新块的 payload 指针（bp）
    if ((bp = mem_sbrk(size)) == (void *)-1)
        return NULL;

    Q(bp, "extend_heap");

    // 设置新空闲块的 header 和 footer（标记为未分配）
    SET_BOUNDARY(bp, size, 0);

    // 设置新块后面的 epilogue header（大小0，已分配），标记堆尾
    PUT(HDRP(NEXT_P(bp)), PACK(0, 1));

    // 合并前后相邻的空闲块，防止内存碎片
    bp = coalesce(bp);

    return bp;
}

static void * coalesce(void * bp)
{
    Q(bp, "coalesce");
    void* prev = PREV_P(bp);
    void* next = NEXT_P(bp);
    size_t prev_alloc_status = GET_BLK_ALLOC(prev);  // 0-free, 1-alloced
    size_t prev_size         = GET_BLK_SIZE(prev);
    size_t next_alloc_status = GET_BLK_ALLOC(next);
    size_t next_size         = GET_BLK_SIZE(next);
    size_t curr_size         = GET_BLK_SIZE(bp);
    //printf("\n===colaesce===\n");
    //printf("prev alloc: %d, next alloc: %d\n", prev_alloc_status, next_alloc_status);

    if (prev_alloc_status && next_alloc_status){
        // 前后都已分配，不合并
        //printf("\n===ok===\n");
        insert_blk(bp);
        return bp;
    }
    else if (!prev_alloc_status && next_alloc_status){
        // 前空闲，后已分配，合并前后两块
        delete_blk(prev);
        size_t new_size = curr_size + prev_size;
        PUT(FTRP(bp), PACK(new_size, 0));
        PUT(HDRP(prev), PACK(new_size, 0));
        bp = prev;
        insert_blk(bp);
    }
    else if (prev_alloc_status && !next_alloc_status){
        // 前已分配，后空闲，合并当前和后面两块
        delete_blk(next);
        size_t new_size = curr_size + next_size;
        PUT(HDRP(bp), PACK(new_size, 0));
        PUT(FTRP(bp), PACK(new_size, 0));
        insert_blk(bp);
    }
    else {
        // 前后都空闲，三块合并
        delete_blk(prev);
        delete_blk(next);
        size_t new_size = curr_size + prev_size + next_size;
        PUT(FTRP(next), PACK(new_size, 0));
        PUT(HDRP(prev), PACK(new_size, 0));
        bp = prev;
        insert_blk(bp);
    }
    //mm_check();
    return bp;
}

static void insert_blk(void *bp)
{
    do { 
        if ((((uintptr_t)(bp)) & DEBUG_MASK) == DEBUG_VALUE) { 
            printf("[DEBUG] %s:%d in %s(): bp=%p size=%zu " "update" "\n", 
                   __FILE__, __LINE__, __func__, 
                   bp, GET_BLK_SIZE(bp));
            if (GET_BLK_SIZE(bp) == 0)
                   cnt++;
        } 
    } while (0);
    size_t size = GET_BLK_SIZE(bp);
    void* list = get_free_list(size);
    int type = get_free_type(size);

    if (free_list[type] != list) {
        printf("Insert error: free list\n");
        exit(0);
    }

    if (list == NULL) {
        update_free_list(bp);
        PUT(PREV(bp), 0);
        PUT(NEXT(bp), 0);
    } else if (bp < list) {
        PUT(PREV(bp), 0);
        PUT(NEXT(bp), (long)list - (long)list_head);
        put_footer_p(bp);
        update_free_list(bp);
    } else {
        void* tmp;
        for (tmp = list; NEXT_BLKP(tmp) != 0; tmp = (char*)list_head + NEXT_BLKP(tmp))
            if (NEXT_BLKP(tmp) > (long)bp - (long)list_head)
                break;
        PUT(PREV(bp), (long)tmp - (long)list_head);
        PUT(NEXT(bp), NEXT_BLKP(tmp));
        put_header_p(bp);
        put_footer_p(bp);
    }
}

static void delete_blk(void* bp)
{
    do { 
        if ((((uintptr_t)(bp)) & DEBUG_MASK) == DEBUG_VALUE) { 
            printf("[DEBUG] %s:%d in %s(): bp=%p size=%zu " "update" "\n", 
                   __FILE__, __LINE__, __func__, 
                   bp, GET_BLK_SIZE(bp));
            if (GET_BLK_SIZE(bp) == 0)
                   cnt++;
        } 
    } while (0);
    size_t size = GET_BLK_SIZE(bp);
    void* list = get_free_list(size);
    int type = get_free_type(size);

    if (free_list[type] != list) {
        printf("Delete error: free list\n");
        exit(0);
    }

    if (list == NULL) {
        mm_check();
        printf("Delete error: list(nil)\n");
        printf("list = %p, type = %d, bp = %p, size = %x\n", list, type, bp, size);
        exit(0);
    }

    if (list == bp) {
        if (NEXT_BLKP(bp) != 0) {
            update_free_list((char*)list_head + NEXT_BLKP(bp));
        } else {
            free_list[type] = NULL;
        }
    } else {
        // bp not the first
        long prev = PREV_BLKP(bp);
        long next = NEXT_BLKP(bp);

        if (!prev) {
            printf("Delete error: prev\n");
            printf("list: %p, bp: %p, prev: %p", list, bp, prev);
            exit(0);
        }
        
        PUT(NEXT((char *)list_head + prev), next);
        if (next) {
            PUT(PREV((char *)list_head + next), prev);
        }
    }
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
    if (size <= DSIZE) {
        aligned_size = 2 * DSIZE;
    } else {
        aligned_size = DSIZE * ((size + 2 * DSIZE - 1) / DSIZE);
    }

    // 在空闲链表（或隐式链表）中寻找合适大小的空闲块
    if ((bp = find_fit(aligned_size)) != NULL) {
        // 找到合适块后，分配该块（可能拆分）
        return place(bp, aligned_size);
    }
    Q(bp, "malloc");
    // 找不到合适空闲块，向堆扩展
    extend_size = MAX(aligned_size, CHUNKSIZE);
    if ((bp = extend_heap(extend_size)) == NULL) 
        return NULL;

    // 新扩展的块分配
    return place(bp, aligned_size);
}

static void *find_fit(size_t size)
{
    void* bp;
    void* best;
    void* list;
    int split = __INT32_MAX__;
    int type = get_free_type(size);
    for (; type < 15; type++) {
        list = free_list[type];
        for (bp = list; bp != list_head && bp != NULL; bp = (char*)list_head + NEXT_BLKP(bp)) {
            //printf("block: %p\n", bp);
            if (size <= GET_BLK_SIZE(bp)) {
                if (best == NULL || split > GET_BLK_SIZE(bp) - size) {
                    best = bp;
                    split = GET_BLK_SIZE(bp) - size;
                }
            }
        }
        if (best)
            return best;
    }
    return best;
}

static void *place(void *bp, size_t size)
{
    size_t curr_size = GET_BLK_SIZE(bp);
    Q(bp, "place");
    if (curr_size - size >= 2*DSIZE) {
        delete_blk(bp);
        // 拆分块，分配前半部分
        SET_BOUNDARY(bp, size, 1);
        // 剩余空闲块在后半部分
        void *next_bp = NEXT_P(bp);
        SET_BOUNDARY(next_bp, curr_size - size, 0);
        
        insert_blk(next_bp);
        return bp;
    } else {
        delete_blk(bp);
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
    Q(bp, "free");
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
    Q(bp, "realloc");
    // 请求大小为0，相当于 free
    if (req_size == 0) {
        mm_free(bp);
        return NULL;
    }

    size_t req_size_aligned;
    size_t curr_size = GET_BLK_SIZE(bp);
    size_t copy_size = curr_size - 8;

    if (copy_size == req_size)
        return bp;

    if (req_size <= DSIZE) {
        req_size_aligned = 2 * DSIZE;
    } else {
        req_size_aligned = DSIZE * ((req_size + 2 * DSIZE - 1) / DSIZE);
    }
    // 如果当前块已经够大
    if (req_size <= copy_size) {
        if (curr_size - req_size_aligned >= 2 * DSIZE) {
            SET_BOUNDARY(bp, req_size_aligned, 1);
            SET_BOUNDARY(NEXT_P(bp), curr_size - req_size_aligned, 0);
            coalesce(NEXT_P(bp));
        }
        return bp;
    }

    void* next = NEXT_P(bp);
    // 计算当前块和下一个块合并后的大小
    size_t next_alloc = GET_BLK_ALLOC(next);
    size_t next_size = GET_BLK_SIZE(next);
    size_t overall_size = curr_size + next_size;
    size_t leftover = overall_size - req_size_aligned;

    if (!next_alloc) {
        if (overall_size >= req_size_aligned) {
            if (leftover >= 2 * DSIZE) {
                delete_blk(next);
                SET_BOUNDARY(bp, req_size_aligned, 1);
                SET_BOUNDARY(next, leftover, 0);
                coalesce(next);
            } else {
                delete_blk(next);
                SET_BOUNDARY(bp, overall_size, 1);
            }
            return bp;
        }
    }
    void* new_bp = mm_malloc(req_size_aligned);
    if (new_bp == NULL)
        return NULL;
    memcpy(new_bp, bp, copy_size);
    mm_free(bp);
    return new_bp;
}

static void put_header_p(void* bp)
{
    Q(bp, "header");
    long prev = PREV_BLKP(bp);
    if (prev)
        PUT(NEXT((char*)list_head + prev), (long)bp - (long)list_head);
    else
        update_free_list(bp);
}

static void put_footer_p(void* bp)
{
    Q(bp, "footer");
    long next = NEXT_BLKP(bp);
    if (next)
        PUT(PREV((char*)list_head + next), (long)bp - (long)list_head);
}

static void* get_free_list(size_t size)
{
    for (size_t i = 0, sz = 16; i < 15; i++, sz *= 2)
        if (size <= sz || i == 14)
            return free_list[i];
}

static int get_free_type(size_t size)
{
    for (size_t i = 0, sz = 16; i < 15; i++, sz *= 2)
        if (size <= sz || i == 14)
            return i;
}

static void update_free_list(void* bp)
{
    size_t size = GET_BLK_SIZE(bp);
    for (size_t i = 0, sz = 16; i < 15; i++, sz *= 2)
        if (size <= sz || i == 14) {
            free_list[i] = bp;
            break;
        }
}


void mm_check()
{
    printf("====================================\n");
    printf("all list: \n");
    for (void* bp = list_head; GET_BLK_SIZE(bp) != 0; bp = NEXT_P(bp)) {
        printf("size: %x, allocate: %d, position: %p, prev: %p\n",
            GET_BLK_SIZE(bp), GET_BLK_ALLOC(bp), bp, PREV_P(bp));
    }
    printf("\n");
    int error = 0;
    for (int i = 0; i < 15; i++) {
        void* list = free_list[i];
        if (list == NULL)
            continue;
            printf("\nfree list%d: %p\n\n", i, list);
            printf("free block: \n");
            for (void* bp = list; bp != list_head && bp != NULL; bp = (char*)list_head + NEXT_BLKP(bp)) {
                printf ("size: %x, allocate: %d, position: %p\n", GET_BLK_SIZE(bp), GET_BLK_ALLOC(bp), bp);
                if (bp == (char*)list_head + NEXT_BLKP(bp)) {
                    printf("error\n");
                    error = 1;
                    break;
                }
            }
    }
    printf("cnt = %d\n", cnt);
    if (error)
        exit(0);
    printf("\nmm_check end\n\n");
    printf("====================================\n\n");
}