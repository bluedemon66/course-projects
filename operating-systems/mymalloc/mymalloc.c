#include "mymalloc.h"
typedef int pid_t;

typedef struct block {
  size_t length;
  struct block *next;
  pid_t owner_tid;
} Block;

#define STRUCTSIZE (((sizeof(Block) + 7) & ~7))
#define MAX_THREADS 64                
#define SYS_gettid 186                
#define INITIAL_CHUNK_SIZE (4 * 4096) 
// 每个线程本地链表对应一个锁
typedef struct {
  Block *head;
  spinlock_t lock;
} ThreadHeap;

static ThreadHeap thread_heaps[MAX_THREADS] = {{0}}; 
static Block *global_free_list = NULL;
static spinlock_t global_lock = {UNLOCKED}; 

static inline pid_t gettid(void) {
  pid_t tid;
  __asm__ volatile("syscall"
                   : "=a"(tid)
                   : "0"(SYS_gettid)
                   : "rcx", "r11", "memory");
  return tid;
}

// 自旋锁操作宏

// 获取线程对应的本地堆
static ThreadHeap *get_thread_heap() {
  pid_t tid = gettid();
  return &thread_heaps[tid % MAX_THREADS];
}

void *mymalloc(size_t size) {
  if (size == 0)
    return NULL;
  size = (size + 7) & ~7; // 8字节对齐
  pid_t tid = gettid();
  ThreadHeap *heap = get_thread_heap();
  Block *curr = NULL, *prev = NULL;
  void *ret = NULL;
  curr = heap->head;
  //-----------
  if (heap->head == NULL) {
    spin_lock(&heap->lock);
    if (heap->head == NULL) { // Double-Check Locking
      size_t chunk_size = INITIAL_CHUNK_SIZE;
      Block *big_block = vmalloc(NULL, chunk_size);
      if (big_block) {
        // 切割大块为多个固定大小的块（例如256B）
        char *current = (char *)big_block;
        size_t block_size = 4096; // 根据测试用例调整
        while (current + STRUCTSIZE + block_size <=
               (char *)big_block + chunk_size) {
          Block *blk = (Block *)current;
          blk->length = block_size;
          blk->next = heap->head;
          blk->owner_tid = tid;
          heap->head = blk;
          current += STRUCTSIZE + block_size;
        }
        // 剩余空间加入全局链表
        if ((char *)big_block + chunk_size - current >= STRUCTSIZE) {
          Block *remain = (Block *)current;
          remain->length =
              (char *)big_block + chunk_size - current - STRUCTSIZE;
          remain->owner_tid = tid;
          spin_lock(&global_lock);
          remain->next = global_free_list;
          global_free_list = remain;
          spin_unlock(&global_lock);
        }
      }
    }
    spin_unlock(&heap->lock);
  }
  //-----------
  // 本地分配尝试（使用本地锁）
  spin_lock(&heap->lock);
  // curr = heap->head;
  while (curr) {
    if (curr->length >= size) {
      // 从链表中解绑
      if (prev)
        prev->next = curr->next;
      else
        heap->head = curr->next;

      // 内存分割逻辑
      if (curr->length > size + STRUCTSIZE) {
        Block *new_remain = (Block *)((char *)curr + STRUCTSIZE + size);
        new_remain = (Block *)(((size_t)new_remain + 7) & ~7);
        size_t remaining =
            (char *)curr + STRUCTSIZE + curr->length - (char *)new_remain;

        if (remaining >= STRUCTSIZE) {
          new_remain->length = remaining - STRUCTSIZE;
          new_remain->next = heap->head;
          new_remain->owner_tid = tid;
          heap->head = new_remain;
          curr->length = size;
        }
      }
      ret = (char *)curr + STRUCTSIZE;
      spin_unlock(&heap->lock);
      return ret;
    }
    prev = curr;
    curr = curr->next;
  }
  spin_unlock(&heap->lock);

  // 全局链表尝试（使用全局锁）
  spin_lock(&global_lock);
  curr = global_free_list;
  prev = NULL;
  while (curr) {
    if (curr->length >= size) {
      if (prev)
        prev->next = curr->next;
      else
        global_free_list = curr->next;

      // 更新归属线程并分割
      curr->owner_tid = tid;
      if (curr->length > size + STRUCTSIZE) {
        Block *new_remain = (Block *)((char *)curr + STRUCTSIZE + size);
        new_remain = (Block *)(((size_t)new_remain + 7) & ~7);
        size_t remaining =
            (char *)curr + STRUCTSIZE + curr->length - (char *)new_remain;

        if (remaining >= STRUCTSIZE) {
          new_remain->length = remaining - STRUCTSIZE;
          spin_lock(&heap->lock); 
          new_remain->next = heap->head;
          heap->head = new_remain;
          spin_unlock(&heap->lock);
          curr->length = size;
        }
      }
      ret = (char *)curr + STRUCTSIZE;
      break;
    }
    prev = curr;
    curr = curr->next;
  }
  spin_unlock(&global_lock);

  if (ret)
    return ret;

  // 分配新内存块
  size_t aligned_length = ((size + STRUCTSIZE + 4095) / 4096) * 4096;
  Block *new_block = vmalloc(NULL, aligned_length);
  if (!new_block)
    return NULL;

  new_block->length = aligned_length - STRUCTSIZE;
  new_block->owner_tid = tid;
  new_block->next = NULL;
  return (char *)new_block + STRUCTSIZE;
}

void myfree(void *ptr) {
  
  return;
}

/*
struct bigblockarr{
    size_t bigblockdex;
    void* bigblock;
    void* ptr;
    struct bigblockarr* next;
    struct bigblockarr* prev;
    size_t size; //after aligent and block header
};
struct block{
    size_t size;
    size_t isfree;
    size_t bigblockdex;
    struct block *next;
    struct block *prev;
    void* ptr;
};

struct heaps {
  void* heap;
  size_t size;
  size_t bigblocknum;
};
//protected by big_lock
struct heaps* heap=NULL;       //write by initialheap and reheap;
struct block *head = NULL;     //write by initiallist;;
struct block *tail = NULL;     //write by splitblock and reheap;
struct bigblockarr* bigblocklisthead=NULL;  //write by initialheap and reheap;
read by blockmerge; delete by blockmerge; struct bigblockarr*
bigblocklisttail=NULL;  //write by initialheap and reheap; delete by blockmerge;
//protected data;

size_t
 blocksize =
    ((sizeof(struct block)) % 8 == 0
         ? sizeof(struct block)
         : sizeof(struct block) + (8 - (sizeof(struct block) % 8))) ;

void initialheap() {
  //spin_lock(&big_lock);
  heap = (struct heaps *)vmalloc(NULL, sizeof(struct heaps));
  bigblocklisthead=(struct bigblockarr*)vmalloc(NULL, sizeof(struct
bigblockarr)); bigblocklisthead->bigblock = vmalloc(NULL, HEAPSIZE);
  bigblocklisthead->bigblockdex = 1;
  bigblocklisthead->next = NULL;
  bigblocklisthead->prev = NULL;
  bigblocklisttail=bigblocklisthead;
  heap->heap = bigblocklisthead->bigblock;
  heap->size = HEAPSIZE;
  heap->bigblocknum=1;
  //spin_unlock(&big_lock);
}
struct block* reheap(size_t size){
    size_t heapsize= HEAPSIZE>(size+2*blocksize)? HEAPSIZE : (size+2*blocksize);
//space for aligent and block struct bigblockarr* newbigblockarr=(struct
bigblockarr*)vmalloc(NULL, sizeof(struct bigblockarr)); newbigblockarr->bigblock
= vmalloc(NULL, heapsize); newbigblockarr->bigblockdex = heap->bigblocknum + 1;
    newbigblockarr->next = NULL;
    newbigblockarr->prev = bigblocklisttail;
    bigblocklisttail->next = newbigblockarr;
    bigblocklisttail = newbigblockarr;
    heap->size += heapsize;
    heap->bigblocknum++;

    struct block* new_block = (struct block*)
((size_t)bigblocklisttail->bigblock%8==0? bigblocklisttail->bigblock :
(char*)bigblocklisttail->bigblock+(8-(size_t)bigblocklisttail->bigblock%8));

    new_block->size = heapsize - blocksize-((char*)new_block -
(char*)bigblocklisttail->bigblock); bigblocklisttail->size=new_block->size;

    new_block->isfree = 1;
    new_block->next = NULL;
    new_block->ptr = (char*)new_block + blocksize;
    bigblocklisttail->ptr=new_block->ptr;

    new_block->prev = tail;
    if (tail) {
        tail->next = new_block;
    }
    tail = new_block;
    new_block->bigblockdex=heap->bigblocknum;
    return new_block;
}

void freeheap() {
  spin_lock(&big_lock);
  vmfree(heap->heap, HEAPSIZE);
  vmfree(heap, heap->size);
  spin_unlock(&big_lock);
}
void* initiallist(size_t size){
  //spin_lock(&big_lock);
  head = (struct block *) ((size_t)heap->heap%8==0? heap->heap :
(char*)heap->heap+(8-(size_t)heap->heap%8));

  head->size = heap->size - ((char*)head - (char*)heap->heap) - blocksize;
  bigblocklisthead->size=head->size;

  head->isfree = 1;
  head->next = NULL;
  head->prev = NULL;
  head->ptr = (char*)head + blocksize;
  bigblocklisthead->ptr=head->ptr;
  tail = head;
  head->bigblockdex=heap->bigblocknum;
  //spin_unlock(&big_lock);
  return head->ptr;
}
struct block *findblock(size_t size){
    struct block *curr = head;
    while (curr && !(curr->isfree && curr->size >= size)){
        curr = curr->next;
    }
    return curr;
}
struct block* splitblock(struct block* block, size_t size){
    //spin_lock(&big_lock);
    struct block* new_block = (struct block*)((char*)block + blocksize + size);
    if (tail == block) {
        tail = new_block;
    }
    new_block->size = block->size - size - blocksize;
    new_block->isfree = 1;
    new_block->next = block->next;
    new_block->ptr = (char*)new_block + blocksize;
    new_block->prev = block;
    new_block->bigblockdex=block->bigblockdex;
    if (block->next) {
        block->next->prev = new_block;
    }
    block->size = size;
    block->isfree = 0;
    block->next = new_block;
    //spin_unlock(&big_lock);
    return block;
}
void* findplaces(size_t size){
  void* res=NULL;
  struct block *curr = findblock(size);
  if (curr) {
    if (curr->size >size+blocksize)
    {
        res = splitblock(curr, size)->ptr;
    }
    else{
        curr->isfree=0;
        res=curr->ptr;
    }
    return res;
  } else {

    return res;
  }
}

struct block *findblockbyaddr(void *ptr){
    //spin_lock(&big_lock);
    struct block *curr =(struct block*) ((char*)ptr-blocksize);
    if (curr && curr->ptr == ptr) {
        curr->isfree = 1;
        return curr;
    }
    //spin_unlock(&big_lock);
    return NULL;
}
void blockmerge(struct block *curr){
    //spin_lock(&big_lock);
    if (curr && curr->next && curr->isfree && curr->next->isfree) {
        if (curr->isfree && curr->next && curr->next->isfree &&
curr->bigblockdex==curr->next->bigblockdex) { struct block *next = curr->next;
            curr->size += next->size + blocksize;
            curr->next = next->next;
            if (curr->next) {
                curr->next->prev = curr;
            }
        }
    }
    if (curr && curr->prev && curr->isfree && curr->prev->isfree &&
curr->bigblockdex==curr->prev->bigblockdex) { if (curr->isfree && curr->prev &&
curr->prev->isfree) { struct block *prev = curr->prev; prev->size += curr->size
+ blocksize; prev->next = curr->next; if (prev->next) { prev->next->prev = prev;
            }
            curr = prev;
        }
    }
#ifdef  BIGBLOCKMERGE
    struct bigblockarr* bigblockcurr = bigblocklisthead;
    while (bigblockcurr && head!=curr) { //at least one block in bigblock;
        if (bigblockcurr->bigblockdex == curr->bigblockdex && bigblockcurr->ptr
== curr->ptr && bigblockcurr->size == curr->size && curr->isfree) { struct
bigblockarr* tmp = bigblockcurr; if (bigblockcurr->prev) {
                bigblockcurr->prev->next = bigblockcurr->next;
            }
            if (bigblockcurr->next) {
                bigblockcurr->next->prev = bigblockcurr->prev;
            }else{
                bigblocktail=bigblockcurr->prev;
            }
            bigblockcurr = bigblockcurr->next;
            if (curr->next){
                curr->next->prev = curr->prev;
            }else{
                tail=curr->prev;
            }
            if (curr->prev){
                curr->prev->next = curr->next;
            }
            vmfree(tmp->bigblock, tmp->size);
            heap->size -= tmp->size;
            //bigblocknum just for tag,no--;
        }
        bigblockcurr = bigblockcurr->next;
    }
#endif
    //spin_unlock(&big_lock);
}

void *mymalloc(size_t size) {
    void* res=NULL;
    size=(size%8==0? size : (size/8+1)*8); //8bytes alignment
    spin_lock(&big_lock);
    if (head == NULL) {
        initialheap();
        initiallist(size);
    }
    res=findplaces(size);
    if (res == NULL) {
          struct block* tmp=reheap(size);
          if (tmp->size>size+blocksize)
          {
            res = splitblock(tmp, size)->ptr;
          }else{
            res=tmp->ptr;
          }

    }
    spin_unlock(&big_lock);
    return res;

}

void myfree(void *ptr) {
    spin_lock(&big_lock);
    struct block *curr = findblockbyaddr(ptr);
    if (curr) {
        blockmerge(curr);
    }
    spin_unlock(&big_lock);
}

*/
/*

*/