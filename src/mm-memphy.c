/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

// #ifdef MM_PAGING
/*
 * PAGING based Memory Management
 * Memory physical module mm/mm-memphy.c
 */

#include "mm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static pthread_mutex_t memphy_lock = PTHREAD_MUTEX_INITIALIZER;

/*
 *  MEMPHY_mv_csr - move MEMPHY cursor
 *  @mp: memphy struct
 *  @offset: offset
 */
int MEMPHY_mv_csr(struct memphy_struct *mp, addr_t offset)
{
   int numstep = 0;

   mp->cursor = 0;
   while (numstep < offset && numstep < mp->maxsz)
   {
      /* Traverse sequentially */
      mp->cursor = (mp->cursor + 1) % mp->maxsz;
      numstep++;
   }

   return 0;
}

/*
 *  MEMPHY_seq_read - read MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @value: obtained value
 */
int MEMPHY_seq_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
   if (mp == NULL)
      return -1;

   if (!mp->rdmflg)
      return -1; /* Not compatible mode for sequential read */

   MEMPHY_mv_csr(mp, addr);
   *value = (BYTE)mp->storage[addr];

   return 0;
}

/*
 *  MEMPHY_read read MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @value: obtained value
 */
int MEMPHY_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
   if (mp == NULL)
      return -1;

   if (mp->rdmflg)
      *value = mp->storage[addr];
   else /* Sequential access device */
      return MEMPHY_seq_read(mp, addr, value);

   return 0;
}

/*
 *  MEMPHY_seq_write - write MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @data: written data
 */
int MEMPHY_seq_write(struct memphy_struct *mp, addr_t addr, BYTE value)
{

   if (mp == NULL)
      return -1;

   if (!mp->rdmflg)
      return -1; /* Not compatible mode for sequential read */

   MEMPHY_mv_csr(mp, addr);
   mp->storage[addr] = value;

   return 0;
}

/*
 *  MEMPHY_write-write MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @data: written data
 */
int MEMPHY_write(struct memphy_struct *mp, addr_t addr, BYTE data)
{
   if (mp == NULL)
      return -1;

   if (mp->rdmflg)
      mp->storage[addr] = data;
   else /* Sequential access device */
      return MEMPHY_seq_write(mp, addr, data);

   return 0;
}

/* Buddy management */
int MEMPHY_buddy_init(struct memphy_struct *mp) {
    int i;
    for (i = 0; i <= MAX_BUDDY_ORDER; i++)
        mp->free_buddy_list[i] = NULL;

    int numfp = mp->maxsz / PAGING64_PAGESZ;
    int current_fpn = 0;

    while (numfp > 0) {
        int order = MAX_BUDDY_ORDER;
        while ((1 << order) > numfp) order--;

        struct framephy_struct *node = malloc(sizeof(struct framephy_struct));
        node->fpn = current_fpn;
        node->owner = NULL;
        node->fp_next = mp->free_buddy_list[order];
        mp->free_buddy_list[order] = node;

        int block_size = (1 << order);
        numfp -= block_size;
        current_fpn += block_size;
    }
    return 0;
}

int MEMPHY_get_free_buddy(struct memphy_struct *mp, int order, addr_t *retfpn) {
    if (order > MAX_BUDDY_ORDER) return -1;

    pthread_mutex_lock(&memphy_lock);

    int i = order;
    while (i <= MAX_BUDDY_ORDER && mp->free_buddy_list[i] == NULL) i++;

    if (i > MAX_BUDDY_ORDER) {
        pthread_mutex_unlock(&memphy_lock);
        return -1;
    }

    struct framephy_struct *node = mp->free_buddy_list[i];
    mp->free_buddy_list[i] = node->fp_next;
    addr_t fpn = node->fpn;
    free(node);

    while (i > order) {
        i--;
        struct framephy_struct *buddy = malloc(sizeof(struct framephy_struct));
        buddy->fpn = fpn + (1 << i);
        buddy->owner = NULL;
        buddy->fp_next = mp->free_buddy_list[i];
        mp->free_buddy_list[i] = buddy;
    }

    *retfpn = fpn;
    pthread_mutex_unlock(&memphy_lock);
    return 0;
}

int MEMPHY_put_free_buddy(struct memphy_struct *mp, addr_t fpn, int order) {
    pthread_mutex_lock(&memphy_lock);

    int i = order;
    while (i < MAX_BUDDY_ORDER) {
        addr_t buddy_fpn = fpn ^ (1 << i);
        struct framephy_struct **prev = &mp->free_buddy_list[i];
        struct framephy_struct *curr = *prev;

        while (curr != NULL && curr->fpn != buddy_fpn) {
            prev = &curr->fp_next;
            curr = *prev;
        }

        if (curr == NULL) break;
        *prev = curr->fp_next;
        free(curr);

        if (fpn > buddy_fpn) fpn = buddy_fpn;
        i++;
    }

    struct framephy_struct *node = malloc(sizeof(struct framephy_struct));
    node->fpn = fpn;
    node->owner = NULL;
    node->fp_next = mp->free_buddy_list[i];
    mp->free_buddy_list[i] = node;

    pthread_mutex_unlock(&memphy_lock);
    return 0;
}

int MEMPHY_get_freefp(struct memphy_struct *mp, addr_t *retfpn)
{
   return MEMPHY_get_free_buddy(mp, 0, retfpn);
}

int MEMPHY_dump(struct memphy_struct *mp)
{
   /*TODO dump memphy contnt mp->storage
   *     for tracing the memory content
   */
   if (mp == NULL) return -1;

   printf("Capacity: %d bytes\n", mp->maxsz);

   printf("Buddy Lists:\n");
   for (int i = 0; i <= MAX_BUDDY_ORDER; i++) {
      int count = 0;
      struct framephy_struct *curr = mp->free_buddy_list[i];
      while (curr) {
         count++;
         curr = curr->fp_next;
      }
      if (count > 0)
         printf("  Order %2d: %d blocks\n", i, count);
   }

   printf("Used Frames:\n");
   int used_count = 0;
   struct framephy_struct *curr = mp->used_fp_list;
   while (curr) {
      used_count++;
      curr = curr->fp_next;
   }

   return 0;
}

int MEMPHY_put_freefp(struct memphy_struct *mp, addr_t fpn)
{
   return MEMPHY_put_free_buddy(mp, fpn, 0);
}

/*
 *  Init MEMPHY struct
 */
int init_memphy(struct memphy_struct *mp, addr_t max_size, int randomflg)
{
   mp->storage = (BYTE *)malloc(max_size * sizeof(BYTE));
   mp->maxsz = max_size;
   memset(mp->storage, 0, max_size * sizeof(BYTE));

   MEMPHY_buddy_init(mp);

   mp->rdmflg = (randomflg != 0) ? 1 : 0;

   if (!mp->rdmflg)
      mp->cursor = 0;

   return 0;
}

// #endif
