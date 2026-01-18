#include "kheap.h"

#include <inc/memlayout.h>
#include <inc/dynamic_allocator.h>
#include <kern/conc/sleeplock.h>
#include <kern/proc/user_environment.h>
#include <kern/mem/memory_manager.h>
#include "../conc/kspinlock.h"


//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//

//==========define the struct and the lists=====================================//
struct KernSpace
{
	LIST_ENTRY(KernSpace) prev_next_info;	/* linked list links */
	unsigned int size;
	uint32 virtual_address;
	bool is_free ;

};
LIST_HEAD(KernSpace_List, KernSpace);
struct KernSpace_List SpacesList ;
struct kspinlock Mylock;

//#define NUM_FRAMES (1024*1024*1024 / PAGE_SIZE)   //4GB/4KB
//int Page_NUM[NUM_FRAMES];
//==============================================
// [1] INITIALIZE KERNEL HEAP:
//==============================================
//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #0 kheap_init [GIVEN]
//Remember to initialize locks (if any)
void kheap_init()
{

	LIST_INIT(&SpacesList);
	init_kspinlock(&Mylock,"lock");
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		initialize_dynamic_allocator(KERNEL_HEAP_START, KERNEL_HEAP_START + DYN_ALLOC_MAX_SIZE);
		set_kheap_strategy(KHP_PLACE_CUSTOMFIT);
		kheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
		kheapPageAllocBreak = kheapPageAllocStart;
	}
	//==================================================================================
	//==================================================================================
}

//==============================================
// [2] GET A PAGE FROM THE KERNEL FOR DA:
//==============================================
int get_page(void* va)
{
	int ret = alloc_page(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE), PERM_WRITEABLE, 1);
	if (ret < 0)
		panic("get_page() in kern: failed to allocate page from the kernel");
	return 0;
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va)
{
	unmap_frame(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE));
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//
//===================================
// [1] ALLOCATE SPACE IN KERNEL HEAP:
//===================================
void* kmalloc(unsigned int size)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #1 kmalloc
	//Your code is here
	//Comment the following line
	//kpanic_into_prompt("kmalloc() is not implemented yet...!!");
	if (size == 0)
		return NULL;
	if(size <=  DYN_ALLOC_MAX_BLOCK_SIZE)
	{
		return alloc_block((uint32)size);
	}
	else
	{
		acquire_kspinlock(&Mylock);
		unsigned int Rsize = ROUNDUP(size, PAGE_SIZE);
		int NumOfPages = Rsize / PAGE_SIZE;
		if (LIST_SIZE(&SpacesList) != 0 )
		{
			int worstSize = Rsize;
			struct KernSpace * worstFrame = NULL;
			struct KernSpace * it;
			LIST_FOREACH(it, &(SpacesList))
			{
				if (it->is_free)
				{
				//search for the same size
					if(it->size == Rsize)
					{
						uint32 VA = it->virtual_address;
						for(int i = 0; i < NumOfPages; i++)
						{
							get_page((void*)VA);
							VA += PAGE_SIZE;
						}
						it->is_free = 0;
						release_kspinlock(&Mylock);
						return (void*)it->virtual_address;
					}
					//update the worst size
					else if(it->size > Rsize && it->size > worstSize)
					{
						worstSize = it->size;
						worstFrame = it;
					}
				}
			}
			if(worstFrame != NULL)
			{
				uint32 VA = worstFrame->virtual_address;
				for(int i = 0; i < NumOfPages; i++)
				{
					get_page((void*)VA);
					VA += PAGE_SIZE;
				}
				//make new element and set its values
				struct KernSpace * newele = (void*)alloc_block(sizeof(struct KernSpace));
				if (!newele)
				{
				    release_kspinlock(&Mylock);
				    return NULL;
				}
				newele->is_free = 1;
				newele->size = worstFrame->size - Rsize;
				newele->virtual_address = (worstFrame->virtual_address) + Rsize;
				LIST_INSERT_AFTER(&(SpacesList), worstFrame,newele);
				//update the current element
				worstFrame->is_free = 0;
				worstFrame->size = Rsize;
				release_kspinlock(&Mylock);
				return (void*)worstFrame->virtual_address;
			}
		}
		//if(kheapPageAllocBreak + Rsize <= KERNEL_HEAP_MAX)
		if(KERNEL_HEAP_MAX - kheapPageAllocBreak >= Rsize)
		{
			uint32 VA = kheapPageAllocBreak;
			struct KernSpace * newele= (void*)alloc_block(sizeof(struct KernSpace));
			if (!newele)
			{
			    release_kspinlock(&Mylock);
			    return NULL;
			}
			newele->is_free = 0;
			newele->size = Rsize;
			newele->virtual_address = VA;
			LIST_INSERT_TAIL(&(SpacesList), newele);
			kheapPageAllocBreak += Rsize;
			for(int i = 0; i < NumOfPages; i++)
			{
				get_page((void*)VA);
				VA += PAGE_SIZE;
			}
			release_kspinlock(&Mylock);
			return (void*)newele->virtual_address;
		}
		else
		{
			release_kspinlock(&Mylock);
			return NULL;
		}
	}

	//TODO: [PROJECT'25.BONUS#3] FAST PAGE ALLOCATOR
}
//=================================
// [2] FREE SPACE FROM KERNEL HEAP:
//=================================
void kfree(void* virtual_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #2 kfree
	//Your code is here
	uint32 va = (uint32)virtual_address;
	if(virtual_address == NULL)
	{
		return;
	}
	if(va >= dynAllocStart && va <= dynAllocEnd) // dynamic alloc
	{
		free_block(virtual_address);
		return ;
	}
	bool is_exist = 0;
	struct KernSpace *frame = NULL;
	LIST_FOREACH(frame, &SpacesList)
	{
		if(frame->virtual_address == va)
		{
			is_exist = 1;
			frame->is_free = 1;
			break;
		}
	}

	if(is_exist == 1)
	{
		acquire_kspinlock(&Mylock);
		// get num of allocated pages and unMap them
		int numOfPages = ROUNDUP(frame->size, PAGE_SIZE) / PAGE_SIZE;
		if(numOfPages == 0)
		{
			release_kspinlock(&Mylock);
			return;
		}
		for(int i = 0; i < numOfPages; i++)
		{
			return_page((void*)(frame->virtual_address + i * PAGE_SIZE));
		}

		struct KernSpace *prev = NULL;
		struct KernSpace *nxt = NULL;

		if(LIST_SIZE(&SpacesList) > 1) // three prob  first  last  middle
		{
			if(frame->virtual_address == LIST_LAST(&SpacesList)->virtual_address) //  if it is the last
			{
				prev = LIST_PREV(frame);
				if(prev != NULL && prev->is_free == 1)
				{
					kheapPageAllocBreak = prev->virtual_address;
					LIST_REMOVE(&SpacesList, frame);
					LIST_REMOVE(&SpacesList, prev);
				}
			}
			if(frame->virtual_address == LIST_FIRST(&SpacesList)->virtual_address) // if it is the first
			{
				nxt = LIST_NEXT(frame);
				if(nxt != NULL && nxt->is_free == 1)
				{
					frame->size += nxt->size;
					LIST_REMOVE(&SpacesList, nxt);
				}
			}
			// middle
			if(!(frame->virtual_address == LIST_FIRST(&SpacesList)->virtual_address || frame->virtual_address == LIST_LAST(&SpacesList)->virtual_address))
			{
				nxt = LIST_NEXT(frame);
				if(nxt != NULL && nxt->is_free == 1)
				{
					frame->size += nxt->size;
					LIST_REMOVE(&SpacesList, nxt);
				}
				prev = LIST_PREV(frame);
				if(prev != NULL && prev->is_free == 1)
				{
					frame->size += prev->size;
					frame->virtual_address = prev->virtual_address;
					LIST_REMOVE(&SpacesList, prev);
				}
			}
		}
		else // size of the list = 1
		{
			kheapPageAllocBreak = kheapPageAllocStart; //move down the kheapBreak
			LIST_REMOVE(&SpacesList, frame);
		}
		release_kspinlock(&Mylock);
	}
	else
	{
		panic("Invalid Address...!!");
	}

	//panic("kfree() is not implemented yet...!!");
}
//=================================
// [3] FIND VA OF GIVEN PA:
//=================================
unsigned int kheap_virtual_address(unsigned int physical_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #3 kheap_virtual_address
	//Your code is here
	//Comment the following line
	//panic("kheap_virtual_address() is not implemented yet...!!");
    /*int Frame_Num = physical_address / PAGE_SIZE;
    int Page_number = Page_NUM[Frame_Num];
    uint32 offset = physical_address % PAGE_SIZE;

    if (Page_number == 0)
    	return 0;
    else if (Page_number == -1)
    	return offset;
    else
    	return (Page_number*PAGE_SIZE) + offset;*/

	struct FrameInfo * frame = to_frame_info(physical_address);
	uint32 off = physical_address % PAGE_SIZE;
	uint32 VA = (frame->PAGE_NUM * PAGE_SIZE) + off;
	uint32 *table = NULL;
	struct FrameInfo * frame2 = get_frame_info(ptr_page_directory, VA, &table);
	if (frame2 == NULL)
		return 0;
	else
		return VA;
	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================
// [4] FIND PA OF GIVEN VA:
//=================================
unsigned int kheap_physical_address(unsigned int virtual_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #4 kheap_physical_address
	//Your code is here
	//Comment the following line
	//panic("kheap_physical_address() is not implemented yet...!!");
	unsigned int *table = NULL;
	struct FrameInfo * frame = get_frame_info(ptr_page_directory, virtual_address, &table);
	if (frame == NULL)
	{
		return 0;
	}

	unsigned int base = to_physical_address(frame);
	unsigned int off = virtual_address & 0xFFF;
	unsigned int PA = base + off;

	return PA;
	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================================================================//
//============================== BONUS FUNCTION ===================================//
//=================================================================================//
// krealloc():

//	Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//	possibly moving it in the heap.
//	If successful, returns the new virtual_address, in which case the old virtual_address must no longer be accessed.
//	On failure, returns a null pointer, and the old virtual_address remains valid.

//	A call with virtual_address = null is equivalent to kmalloc().
//	A call with new_size = zero is equivalent to kfree().

extern __inline__ uint32 get_block_size(void *va);

void *krealloc(void *virtual_address, uint32 new_size)
{
	//TODO: [PROJECT'25.BONUS#2] KERNEL REALLOC - krealloc
	//Your code is here
//	if(virtual_address == NULL)
//	{
//		return kmalloc(new_size);
//	}
//	if(new_size == 0)
//	{
//		kfree(virtual_address);
//		return NULL;
//	}
//	//uint32 new_VA = (uint32)kmalloc(new_size);
//	if (kmalloc(new_size) != NULL)
//	{
//		kfree(virtual_address);
//		return kmalloc(new_size);
//	}
//	else
//		return NULL;
	//Comment the following line
	panic("krealloc() is not implemented yet...!!");
}
