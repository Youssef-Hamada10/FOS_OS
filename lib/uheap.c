#include <inc/lib.h>

//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//

//==============================================
// [1] INITIALIZE USER HEAP:
//==============================================
struct UserSpace
{
	LIST_ENTRY(UserSpace) prev_next_info;	/* linked list links */
	unsigned int size;
	uint32 virtual_address;
	bool is_free ;
};
LIST_HEAD(UserSpace_List, UserSpace);
struct UserSpace_List SpacesList;


int __firstTimeFlag = 1;
void uheap_init()
{
	if(__firstTimeFlag)
	{
		LIST_INIT(&SpacesList);
		initialize_dynamic_allocator(USER_HEAP_START, USER_HEAP_START + DYN_ALLOC_MAX_SIZE);
		uheapPlaceStrategy = sys_get_uheap_strategy();
		uheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
		uheapPageAllocBreak = uheapPageAllocStart;

		__firstTimeFlag = 0;
	}
}

//==============================================
// [2] GET A PAGE FROM THE KERNEL FOR DA:
//==============================================
int get_page(void* va)
{
	int ret = __sys_allocate_page(ROUNDDOWN(va, PAGE_SIZE), PERM_USER|PERM_WRITEABLE|PERM_UHPAGE);
	if (ret < 0)
		panic("get_page() in user: failed to allocate page from the kernel");
	return 0;
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va)
{
	int ret = __sys_unmap_frame(ROUNDDOWN((uint32)va, PAGE_SIZE));
	if (ret < 0)
		panic("return_page() in user: failed to return a page to the kernel");
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//=================================
// [1] ALLOCATE SPACE IN USER HEAP:
//=================================
void* malloc(uint32 size)
{
	//==============================================================
	//DON'T CHANGE THIS CODE========================================
	uheap_init();
	if (size == 0) return NULL ;
	//==============================================================
	//TODO: [PROJECT'25.IM#2] USER HEAP - #1 malloc
	//Your code is here
	if(size <=  DYN_ALLOC_MAX_BLOCK_SIZE)
	{
		return alloc_block((uint32)size);
	}
	else
	{
		unsigned int Rsize = ROUNDUP(size, PAGE_SIZE);
		int NumOfPages = Rsize / PAGE_SIZE;
		if (LIST_SIZE(&SpacesList) != 0 )
		{
			int worstSize = Rsize;
			struct UserSpace * worstFrame = NULL;
			struct UserSpace * it;
			LIST_FOREACH(it, &(SpacesList))
			{
				if (it->is_free)
				{
				//search for the same size
					if(it->size == Rsize)
					{
						it->is_free = 0;
						sys_allocate_user_mem(it->virtual_address, it->size);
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
				//make new element and set its values
				struct UserSpace * newele = (void*)alloc_block(sizeof(struct UserSpace));
				if (!newele)
				{
					return NULL;
				}
				newele->is_free = 1;
				newele->size = worstFrame->size - Rsize;
				newele->virtual_address = (worstFrame->virtual_address) + Rsize;
				LIST_INSERT_AFTER(&(SpacesList), worstFrame,newele);
				//update the current element
				worstFrame->is_free = 0;
				worstFrame->size = Rsize;
				sys_allocate_user_mem(worstFrame->virtual_address, Rsize);
				return (void*)worstFrame->virtual_address;
			}
		}
		//if(kheapPageAllocBreak + Rsize <= KERNEL_HEAP_MAX)
		if(USER_HEAP_MAX - uheapPageAllocBreak >= Rsize)
		{
			struct UserSpace * newele= (void*)alloc_block(sizeof(struct UserSpace));
			if (!newele)
			{
				return NULL;
			}
			newele->is_free = 0;
			newele->size = Rsize;
			newele->virtual_address = uheapPageAllocBreak;
			LIST_INSERT_TAIL(&(SpacesList), newele);
			uheapPageAllocBreak += Rsize;
			sys_allocate_user_mem(newele->virtual_address, Rsize);
			return (void*)newele->virtual_address;
		}
		else
		{
			return NULL;
		}
	}
	//Comment the following line
	//panic("malloc() is not implemented yet...!!");
}

//=================================
// [2] FREE SPACE FROM USER HEAP:
//=================================
void free(void* virtual_address)
{
	//TODO: [PROJECT'25.IM#2] USER HEAP - #3 free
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
	struct UserSpace *frame = NULL;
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
		sys_free_user_mem(frame->virtual_address,frame->size);
		// ptrs to get nxt, prev frames
		struct UserSpace *prev = NULL;
		struct UserSpace *nxt = NULL;

		if(LIST_SIZE(&SpacesList) > 1) // three prob  first  last  middle
		{
			if(frame->virtual_address == LIST_LAST(&SpacesList)->virtual_address) //  if it is the last
			{
				prev = LIST_PREV(frame);
				if(prev != NULL && prev->is_free == 1)
				{
					uheapPageAllocBreak = prev->virtual_address;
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
			uheapPageAllocBreak = uheapPageAllocStart; //move down the kheapBreak
			LIST_REMOVE(&SpacesList, frame);
		}
	}
	else
	{
		panic("Invalid Address...!!");
	}

	//panic("kfree() is not implemented yet...!!");
	//Comment the following line
	//panic("free() is not implemented yet...!!");
}

//=================================
// [3] ALLOCATE SHARED VARIABLE:
//=================================
void* smalloc(char *sharedVarName, uint32 size, uint8 isWritable)
{
	uheap_init();

	if (size == 0) return NULL;

	//page alignment
	uint32 rounded_size = ROUNDUP(size, PAGE_SIZE);
	struct UserSpace *target_node = NULL;
	struct UserSpace *worst_fit_node = NULL;
	uint32 max_size = 0;

	// Exact Fit
	// Worst Fit
	struct UserSpace *iterator;
	LIST_FOREACH(iterator, &SpacesList)
	{
		if (iterator->is_free && iterator->size >= rounded_size)
		{
			if (iterator->size == rounded_size)
			{
				target_node = iterator;
				break;
			}

			if (iterator->size > max_size)
			{
				max_size = iterator->size;
				worst_fit_node = iterator;
			}
		}
	}

	if (target_node == NULL)
	{
		target_node = worst_fit_node;
	}

	void* ret_va = NULL;
	struct UserSpace *allocated_node = NULL;

	if (target_node != NULL)
	{
		if (target_node->size > rounded_size)
		{
			struct UserSpace *new_node = (struct UserSpace*)alloc_block(sizeof(struct UserSpace));
			if (new_node != NULL)
			{
				new_node->size = target_node->size - rounded_size;
				new_node->virtual_address = target_node->virtual_address + rounded_size;
				new_node->is_free = 1;
				LIST_INSERT_AFTER(&SpacesList, target_node, new_node);

				target_node->size = rounded_size;
			}
			else
			{

				return NULL;
			}
		}
		target_node->is_free = 0;
		ret_va = (void*)target_node->virtual_address;
		allocated_node = target_node;
	}
	else if ((USER_HEAP_MAX - uheapPageAllocBreak) >= rounded_size)
	{
		struct UserSpace *new_node = (struct UserSpace*)alloc_block(sizeof(struct UserSpace));
		if (new_node != NULL)
		{
			new_node->size = rounded_size;
			new_node->virtual_address = uheapPageAllocBreak;
			new_node->is_free = 0;
			LIST_INSERT_TAIL(&SpacesList, new_node);

			ret_va = (void*)uheapPageAllocBreak;
			uheapPageAllocBreak += rounded_size;
			allocated_node = new_node;
		}
	}

	if (ret_va != NULL)
	{
		int ret = sys_create_shared_object(sharedVarName, size, isWritable, ret_va);
		if (ret < 0)
		{
			// If creation failed, rollback (mark block as free)
			if (allocated_node != NULL)
			{
				allocated_node->is_free = 1;
			}
			return NULL;
		}
	}

	return ret_va;
}

//========================================
// [4] SHARE ON ALLOCATED SHARED VARIABLE:
//========================================
void* sget(int32 ownerEnvID, char *sharedVarName)
{
	// 1. Initialize the heap (if not already done)
	uheap_init();

	// 2. Get the size of the shared variable from the Kernel
	int size = sys_size_of_shared_object(ownerEnvID, sharedVarName);

	// 3. If not exists, return NULL
	if (size == E_SHARED_MEM_NOT_EXISTS)
	{
		return NULL;
	}

	// Round up the size to the nearest page boundary
	uint32 rounded_size = ROUNDUP(size, PAGE_SIZE);

	// 4. Apply CUSTOM FIT strategy (Exact Fit -> Worst Fit)
	struct UserSpace *target_node = NULL;
	struct UserSpace *worst_fit_node = NULL;
	uint32 max_size = 0;

	struct UserSpace *iterator;
	LIST_FOREACH(iterator, &SpacesList)
	{
		if (iterator->is_free && iterator->size >= rounded_size)
		{
			// Priority 1: Exact Fit
			if (iterator->size == rounded_size)
			{
				target_node = iterator;
				break; // Stop immediately if exact fit found
			}

			// Priority 2: Worst Fit (Track the largest block that fits)
			if (iterator->size > max_size)
			{
				max_size = iterator->size;
				worst_fit_node = iterator;
			}
		}
	}

	// If no exact fit was found, use the worst fit found (if any)
	if (target_node == NULL)
	{
		target_node = worst_fit_node;
	}

	void* ret_va = NULL;

	// Case A: Found a suitable block in the Free List
	if (target_node != NULL)
	{
		// Split logic: If the block is larger than needed
		if (target_node->size > rounded_size)
		{
			struct UserSpace *new_node = (struct UserSpace*)alloc_block(sizeof(struct UserSpace));
			if (new_node != NULL)
			{
				new_node->size = target_node->size - rounded_size;
				new_node->virtual_address = target_node->virtual_address + rounded_size;
				new_node->is_free = 1;
				LIST_INSERT_AFTER(&SpacesList, target_node, new_node);

				target_node->size = rounded_size;
			}
			else
			{
				// Allocation for metadata failed
				return NULL;
			}
		}
		// Mark as used
		target_node->is_free = 0;
		ret_va = (void*)target_node->virtual_address;
	}
	// Case B: No suitable block found, check if we can extend the heap
	else if ((USER_HEAP_MAX - uheapPageAllocBreak) >= rounded_size)
	{
		struct UserSpace *new_node = (struct UserSpace*)alloc_block(sizeof(struct UserSpace));
		if (new_node != NULL)
		{
			new_node->size = rounded_size;
			new_node->virtual_address = uheapPageAllocBreak;
			new_node->is_free = 0;
			LIST_INSERT_TAIL(&SpacesList, new_node);

			ret_va = (void*)uheapPageAllocBreak;
			uheapPageAllocBreak += rounded_size;

			target_node = new_node; // Keep track for rollback
		}
		else
		{
			return NULL;
		}
	}
	else
	{
		// No space in free list and cannot extend heap
		return NULL;
	}

	// 5. Call sys_get_shared_object(...) to invoke the Kernel
	if (ret_va != NULL)
	{
		int ret = sys_get_shared_object(ownerEnvID, sharedVarName, ret_va);
		if (ret < 0)
		{
			// If mapping failed, rollback: mark the block as free
			if (target_node != NULL)
			{
				target_node->is_free = 1;
			}
			return NULL;
		}
	}

	return ret_va;
}


//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//


//=================================
// REALLOC USER SPACE:
//=================================
//	Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//	possibly moving it in the heap.
//	If successful, returns the new virtual_address, in which case the old virtual_address must no longer be accessed.
//	On failure, returns a null pointer, and the old virtual_address remains valid.

//	A call with virtual_address = null is equivalent to malloc().
//	A call with new_size = zero is equivalent to free().

//  Hint: you may need to use the sys_move_user_mem(...)
//		which switches to the kernel mode, calls move_user_mem(...)
//		in "kern/mem/chunk_operations.c", then switch back to the user mode here
//	the move_user_mem() function is empty, make sure to implement it.
void *realloc(void *virtual_address, uint32 new_size)
{
	//==============================================================
	//DON'T CHANGE THIS CODE========================================
	uheap_init();
	//==============================================================
	panic("realloc() is not implemented yet...!!");
}


//=================================
// FREE SHARED VARIABLE:
//=================================
//	This function frees the shared variable at the given virtual_address
//	To do this, we need to switch to the kernel, free the pages AND "EMPTY" PAGE TABLES
//	from main memory then switch back to the user again.
//
//	use sys_delete_shared_object(...); which switches to the kernel mode,
//	calls delete_shared_object(...) in "shared_memory_manager.c", then switch back to the user mode here
//	the delete_shared_object() function is empty, make sure to implement it.
void sfree(void* virtual_address)
{
	//TODO: [PROJECT'25.BONUS#5] EXIT #2 - sfree
	//Your code is here
	//Comment the following line
	panic("sfree() is not implemented yet...!!");

	//	1) you should find the ID of the shared variable at the given address
	//	2) you need to call sys_freeSharedObject()
}


//==================================================================================//
//========================== MODIFICATION FUNCTIONS ================================//
//==================================================================================//
