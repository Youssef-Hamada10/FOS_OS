#include <inc/assert.h>
#include <inc/string.h>
#include "../inc/dynamic_allocator.h"

//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//==================================
// [1] GET PAGE VA:
//==================================
__inline__ uint32 to_page_va(struct PageInfoElement *ptrPageInfo)
{
	//Get start VA of the page from the corresponding Page Info pointer
	int idxInPageInfoArr = (ptrPageInfo - pageBlockInfoArr);
	return dynAllocStart + (idxInPageInfoArr << PGSHIFT);
}
__inline__ unsigned int nearest_pow_2(uint32 s)
{
		s--;
		s|=s>>1;
		s|=s>>2;
		s|=s>>4;
		s|=s>>8;
		s|=s>>16;
		s++;
	  return s;
}

__inline__ unsigned int log2_c(unsigned int x)
{
	unsigned int count=0;
		while(x>>=1)
		{
		count++;
		}
	return count;
}
//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//
//==================================
// [1] INITIALIZE DYNAMIC ALLOCATOR:
//==================================
bool is_initialized =0;

void initialize_dynamic_allocator(uint32 daStart, uint32 daEnd)
{	/*1-DA Limits
	Start and end of the dynamic alloc in Heap*/
	{
		assert(daEnd <= daStart + DYN_ALLOC_MAX_SIZE);
		is_initialized = 0;
	}
	dynAllocStart=daStart;
	dynAllocEnd=daEnd;

	int num_of_pages=(int)(daEnd - daStart) / PAGE_SIZE;

for (int i = 0; i < num_of_pages; ++i)
{
	pageBlockInfoArr[i].block_size = 0;
	pageBlockInfoArr[i].num_of_free_blocks = 0;
}
	LIST_INIT(&freePagesList);
	for (int i=0;i<num_of_pages;i++)
{
		LIST_INSERT_TAIL(&freePagesList,&pageBlockInfoArr[i]);
}


	int size =LOG2_MAX_SIZE - LOG2_MIN_SIZE + 1;

	for (int i =0;i<size;i++)
{
		LIST_INIT(&freeBlockLists[i]);
}


	is_initialized =1;



	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================

	//==================================================================================
	//==================================================================================
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #1 initialize_dynamic_allocator
	//Your code is here
	//Comment the following line
	//panic("initialize_dynamic_allocator() Not implemented yet");

}

//===========================
// [2] GET BLOCK SIZE:
//===========================
__inline__ uint32 get_block_size(void *va)
{
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #2 get_block_size
	//Your code is here
    uint32 vaddress = (uint32)va;
    assert (vaddress >= dynAllocStart && vaddress < dynAllocEnd);
	int curPage = (vaddress - dynAllocStart) / PAGE_SIZE;
	int blockSize = pageBlockInfoArr[curPage].block_size;
	return blockSize;
	//Comment the following line
	//panic("get_block_size() Not implemented yet");
}
//===========================
// 3) ALLOCATE BLOCK:
//===========================

void *alloc_block(uint32 size)
{

	assert(size <= DYN_ALLOC_MAX_BLOCK_SIZE);


	//1-For the given size find its nearest pow-2
	if(size==0)
	{
		panic("Cannot Alloc Block Size from this size");
	}

	//if the size smaller than 8 bytes then max it 8 bytes (smallest size of a block)
	if(size<=DYN_ALLOC_MIN_BLOCK_SIZE)
	{
			size=DYN_ALLOC_MIN_BLOCK_SIZE ;
	}
	//the size is in the range-->nearest power of 2 from 8~~2048
	else
	{
		size=nearest_pow_2(size);
	}


	unsigned int s = (unsigned int) size;
	//index of the freeBlockLists by log2(size) -3
	unsigned int index = log2_c(s) - LOG2_MIN_SIZE;
	//max size of the array is 9-->8,16,32,64,128...,2048
	const int max_size = LOG2_MAX_SIZE - LOG2_MIN_SIZE+1;

	//case#1:if a free block exists in freeBlockLists (freeBlockLists !=NULL)
	//	-Allocate it and update the data structures
	//	-take this entry address of block and return it to user or kernel depends on who is requesting
	if (!LIST_EMPTY(&freeBlockLists[index]))
	{
		//Take the address of the block from freeBlockLists
		struct BlockElement *block_address=LIST_FIRST(&(freeBlockLists[index]));
		//Remove the block from freeBlockLists
	   LIST_REMOVE(&(freeBlockLists[index]),block_address);

	   //get the page address that the block belongs to

		uint32 page_address =ROUNDDOWN((uint32)block_address,PAGE_SIZE);

		//Get start VA of the page from the corresponding Page Info pointer
		int page_index=(page_address-dynAllocStart) >> PGSHIFT;

		//update the data structures:mark the block allocated in pageBlockInfo and subtract num of free blocks
		if (pageBlockInfoArr[page_index].num_of_free_blocks > 0)
         	{
				pageBlockInfoArr[page_index].num_of_free_blocks--;
			}
		return (void *)block_address;
	}


	//case #2:if the nearest power of 2 of given size is not available in freeBlockLists and a freepage exists
	if (!LIST_EMPTY(&freePagesList)&&LIST_EMPTY(&freeBlockLists[index]))
	{
		//-take a free page from freepageslist (allocate it from os allocator)
		struct PageInfoElement *ptr_free_page=LIST_FIRST(&freePagesList);
		LIST_REMOVE(&(freePagesList),ptr_free_page);
		uint32 page_va=to_page_va(ptr_free_page);
		get_page((void*) page_va);	//get a page from the Kernel Page Allocator for DA (i.e. Allocate it)

		//-divide the page into blocks with the desired size

		int no_of_blocks=PAGE_SIZE/s;//page divided into block size
		//-add these blocks to the corresponding list
		for (uint32 i=0;i<no_of_blocks;++i)
			{

				uint32 var = ((uint32)page_va + i * s);
				struct BlockElement* block = (struct BlockElement*) var;
				LIST_INSERT_TAIL(&(freeBlockLists[index]),block);
			}
		ptr_free_page->block_size=s;
		//ptr_free_page->num_of_free_blocks=no_of_blocks-1;
		ptr_free_page->num_of_free_blocks=(uint32) no_of_blocks;

		//allocate a block and update the data structures
		struct BlockElement *block_address=LIST_FIRST(&(freeBlockLists[index]));
		//Remove the size of the block from the freeBlockLists
		LIST_REMOVE(&freeBlockLists[index],block_address);
		if (ptr_free_page->num_of_free_blocks > 0)
			ptr_free_page->num_of_free_blocks--;
		return (void*)block_address;
	}
	//case #3:if no free pages list and no free block in freeBlockLists[index]
	//allocate block from the next list(s)(take any free block size from freeBlocklists)

	//loop over the next sizes and check if it is not the last one
	for (int bigger_index = (int)index + 1; bigger_index < max_size; ++bigger_index)
	{
		if (!LIST_EMPTY(&freeBlockLists[bigger_index]))
		{
			struct BlockElement* first_block = LIST_FIRST(&freeBlockLists[bigger_index]);

			LIST_REMOVE(&freeBlockLists[bigger_index], first_block);

			uint32 page_va = ROUNDDOWN((uint32)first_block, PAGE_SIZE);
			int page_index = (page_va - dynAllocStart) >> PGSHIFT;
			if (pageBlockInfoArr[page_index].num_of_free_blocks > 0)
				pageBlockInfoArr[page_index].num_of_free_blocks--;
			return (void*)first_block;
		}
	}
    panic("Out of memory");
}
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================

	//==================================================================================
	//==================================================================================
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #3 alloc_block
	//Your code is here
	//Comment the following line
	//panic("alloc_block() Not implemented yet");

	//TODO: [PROJECT'25.BONUS#1] DYNAMIC ALLOCATOR - block if no free block


//===========================
// [4] FREE BLOCK:
//===========================
void free_block(void *va)
{
    if (va == NULL)
    {
        return;
    }

    uint32 vaddress = (uint32)va;
    assert((uint32)va >= dynAllocStart && (uint32)va < dynAllocEnd);
    uint32 blockSize = get_block_size(va);

    //  page-based allocation (> 2KB)
    if (blockSize == 0)
    {
        return_page(va);
        return	;
    }

    //Compute the power of 2
	uint32 minSize = 8;      // Start from minimum block size (2^3)
    int list_index = 0;

    while (minSize < blockSize)
    {
        minSize <<= 1;  // Multiply by 2
        list_index++;
    }

    //Align the address to the block start
    uint32 heapOffset = vaddress - dynAllocStart;
    uint32 aligned_offset = heapOffset & ~(minSize - 1);
    uint32 startAddress = dynAllocStart + aligned_offset;

    struct BlockElement *freeBlock = (struct BlockElement *)startAddress;

    //Insert the block into free list
    LIST_INSERT_HEAD(&freeBlockLists[list_index], freeBlock);

    uint32 page_index = (startAddress - dynAllocStart) / PAGE_SIZE;
    struct PageInfoElement *ptr_page_info = &pageBlockInfoArr[page_index];

    ptr_page_info->num_of_free_blocks++;

    uint32 freeBLKs = PAGE_SIZE / minSize;

    if (ptr_page_info->num_of_free_blocks == freeBLKs)
    {
        // Remove ALL blocks of this page from the free list
        struct BlockElement *current = LIST_FIRST(&freeBlockLists[list_index]);
        while (current != NULL)
        {
            struct BlockElement *next = LIST_NEXT(current);

            uint32 current_page_idx = ((uint32)current - dynAllocStart) / PAGE_SIZE;
            if (current_page_idx == page_index)
            {
                LIST_REMOVE(&freeBlockLists[list_index], current);
            }
            current = next;
        }

        // Return the page
        return_page((void *)startAddress);

        // Add page info to free pages list
        LIST_INSERT_HEAD(&freePagesList, ptr_page_info);

        ptr_page_info->block_size = 0;
        ptr_page_info->num_of_free_blocks = 0;
    }
}


//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//

//===========================
// [1] REALLOCATE BLOCK:
//===========================
void *realloc_block(void* va, uint32 new_size)
{
	//TODO: [PROJECT'25.BONUS#2] KERNEL REALLOC - realloc_block
	//Your code is here
	//Comment the following line
	panic("realloc_block() Not implemented yet");
}
