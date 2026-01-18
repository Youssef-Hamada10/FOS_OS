/*
 * fault_handler.c
 *
 *  Created on: Oct 12, 2022
 *      Author: HP
 */

#include "trap.h"
#include <kern/proc/user_environment.h>
#include <kern/cpu/sched.h>
#include <kern/cpu/cpu.h>
#include <kern/disk/pagefile_manager.h>
#include <kern/mem/memory_manager.h>
#include <kern/mem/kheap.h>

//2014 Test Free(): Set it to bypass the PAGE FAULT on an instruction with this length and continue executing the next one
// 0 means don't bypass the PAGE FAULT
uint8 bypassInstrLength = 0;

// Clock Type (Used In Modified Clock Replacement Algorithm)
typedef enum { NONE = 0, NORMAL = 1, MODIFIED = 2} Clock;

//===============================
// REPLACEMENT STRATEGIES
//===============================
//2020
void setPageReplacmentAlgorithmLRU(int LRU_TYPE)
{
	assert(LRU_TYPE == PG_REP_LRU_TIME_APPROX || LRU_TYPE == PG_REP_LRU_LISTS_APPROX);
	_PageRepAlgoType = LRU_TYPE ;
}
void setPageReplacmentAlgorithmCLOCK(){_PageRepAlgoType = PG_REP_CLOCK;}
void setPageReplacmentAlgorithmFIFO(){_PageRepAlgoType = PG_REP_FIFO;}
void setPageReplacmentAlgorithmModifiedCLOCK(){_PageRepAlgoType = PG_REP_MODIFIEDCLOCK;}
/*2018*/ void setPageReplacmentAlgorithmDynamicLocal(){_PageRepAlgoType = PG_REP_DYNAMIC_LOCAL;}
/*2021*/ void setPageReplacmentAlgorithmNchanceCLOCK(int PageWSMaxSweeps){_PageRepAlgoType = PG_REP_NchanceCLOCK;  page_WS_max_sweeps = PageWSMaxSweeps;}
/*2024*/ void setFASTNchanceCLOCK(bool fast){ FASTNchanceCLOCK = fast; };
/*2025*/ void setPageReplacmentAlgorithmOPTIMAL(){ _PageRepAlgoType = PG_REP_OPTIMAL; };

//2020
uint32 isPageReplacmentAlgorithmLRU(int LRU_TYPE){return _PageRepAlgoType == LRU_TYPE ? 1 : 0;}
uint32 isPageReplacmentAlgorithmCLOCK(){if(_PageRepAlgoType == PG_REP_CLOCK) return 1; return 0;}
uint32 isPageReplacmentAlgorithmFIFO(){if(_PageRepAlgoType == PG_REP_FIFO) return 1; return 0;}
uint32 isPageReplacmentAlgorithmModifiedCLOCK(){if(_PageRepAlgoType == PG_REP_MODIFIEDCLOCK) return 1; return 0;}
/*2018*/ uint32 isPageReplacmentAlgorithmDynamicLocal(){if(_PageRepAlgoType == PG_REP_DYNAMIC_LOCAL) return 1; return 0;}
/*2021*/ uint32 isPageReplacmentAlgorithmNchanceCLOCK(){if(_PageRepAlgoType == PG_REP_NchanceCLOCK) return 1; return 0;}
/*2021*/ uint32 isPageReplacmentAlgorithmOPTIMAL(){if(_PageRepAlgoType == PG_REP_OPTIMAL) return 1; return 0;}

//===============================
// PAGE BUFFERING
//===============================
void enableModifiedBuffer(uint32 enableIt){_EnableModifiedBuffer = enableIt;}
uint8 isModifiedBufferEnabled(){  return _EnableModifiedBuffer ; }

void enableBuffering(uint32 enableIt){_EnableBuffering = enableIt;}
uint8 isBufferingEnabled(){  return _EnableBuffering ; }

void setModifiedBufferLength(uint32 length) { _ModifiedBufferLength = length;}
uint32 getModifiedBufferLength() { return _ModifiedBufferLength;}

//===============================
// FAULT HANDLERS
//===============================

//==================
// [0] INIT HANDLER:
//==================
void fault_handler_init()
{
	//setPageReplacmentAlgorithmLRU(PG_REP_LRU_TIME_APPROX);
	//setPageReplacmentAlgorithmOPTIMAL();
	setPageReplacmentAlgorithmCLOCK();
	//setPageReplacmentAlgorithmModifiedCLOCK();
	enableBuffering(0);
	enableModifiedBuffer(0) ;
	setModifiedBufferLength(1000);
}
//==================
// [1] MAIN HANDLER:
//==================
/*2022*/
uint32 last_eip = 0;
uint32 before_last_eip = 0;
uint32 last_fault_va = 0;
uint32 before_last_fault_va = 0;
int8 num_repeated_fault  = 0;
extern uint32 sys_calculate_free_frames() ;

struct Env* last_faulted_env = NULL;
void fault_handler(struct Trapframe *tf)
{
	/******************************************************/
	// Read processor's CR2 register to find the faulting address
	uint32 fault_va = rcr2();
	//cprintf("************Faulted VA = %x************\n", fault_va);
	//	print_trapframe(tf);
	/******************************************************/

	//If same fault va for 3 times, then panic
	//UPDATE: 3 FAULTS MUST come from the same environment (or the kernel)
	struct Env* cur_env = get_cpu_proc();
	if (last_fault_va == fault_va && last_faulted_env == cur_env)
	{
		num_repeated_fault++ ;
		if (num_repeated_fault == 3)
		{
			print_trapframe(tf);
			panic("Failed to handle fault! fault @ at va = %x from eip = %x causes va (%x) to be faulted for 3 successive times\n", before_last_fault_va, before_last_eip, fault_va);
		}
	}
	else
	{
		before_last_fault_va = last_fault_va;
		before_last_eip = last_eip;
		num_repeated_fault = 0;
	}
	last_eip = (uint32)tf->tf_eip;
	last_fault_va = fault_va ;
	last_faulted_env = cur_env;
	/******************************************************/
	//2017: Check stack overflow for Kernel
	int userTrap = 0;
	if ((tf->tf_cs & 3) == 3) {
		userTrap = 1;
	}
	if (!userTrap)
	{
		struct cpu* c = mycpu();
		//cprintf("trap from KERNEL\n");
		if (cur_env && fault_va >= (uint32)cur_env->kstack && fault_va < (uint32)cur_env->kstack + PAGE_SIZE)
			panic("User Kernel Stack: overflow exception!");
		else if (fault_va >= (uint32)c->stack && fault_va < (uint32)c->stack + PAGE_SIZE)
			panic("Sched Kernel Stack of CPU #%d: overflow exception!", c - CPUS);
#if USE_KHEAP
		if (fault_va >= KERNEL_HEAP_MAX)
			panic("Kernel: heap overflow exception!");
#endif
	}
	//2017: Check stack underflow for User
	else
	{
		//cprintf("trap from USER\n");
		if (fault_va >= USTACKTOP && fault_va < USER_TOP)
			panic("User: stack underflow exception!");
	}

	//get a pointer to the environment that caused the fault at runtime
	//cprintf("curenv = %x\n", curenv);
	struct Env* faulted_env = cur_env;
	if (faulted_env == NULL)
	{
		cprintf("\nFaulted VA = %x\n", fault_va);
		print_trapframe(tf);
		panic("faulted env == NULL!");
	}
	//check the faulted address, is it a table or not ?
	//If the directory entry of the faulted address is NOT PRESENT then
	if ( (faulted_env->env_page_directory[PDX(fault_va)] & PERM_PRESENT) != PERM_PRESENT)
	{
		faulted_env->tableFaultsCounter ++ ;
		table_fault_handler(faulted_env, fault_va);
	}
	else
	{
		if (userTrap)
		{
			/*============================================================================================*/
			//TODO: [PROJECT'25.GM#3] FAULT HANDLER I - #2 Check for invalid pointers
			//(e.g. pointing to unmarked user heap page, kernel or wrong access rights),
			//your code is here
			/*============================================================================================*/

			// If The Faulted Virtual Address Exceeded User Allowed Space
			if (fault_va >= USER_LIMIT) {
				env_exit();
			}

			int permission = pt_get_page_permissions(faulted_env->env_page_directory, fault_va);
			// If The Page Was For Supervisor(e.g: OS)
			if ((permission & PERM_PRESENT) == PERM_PRESENT) {
				if (
					(permission & PERM_USER) != PERM_USER ||
					(permission & PERM_WRITEABLE) != PERM_WRITEABLE
					) {
					env_exit();
				}
			}

			// If Faulted Virtual Address Was Unmapped (In Disk)
			if (fault_va >= USER_HEAP_START && fault_va <= USER_HEAP_MAX) {
				if (
					(permission & PERM_PRESENT) != PERM_PRESENT &&
					(permission & PERM_UHPAGE) != PERM_UHPAGE
					) {
					env_exit();
				}
			}
		}

		/*2022: Check if fault due to Access Rights */
		int perms = pt_get_page_permissions(faulted_env->env_page_directory, fault_va);
		if (perms & PERM_PRESENT)
			panic("Page @va=%x is exist! page fault due to violation of ACCESS RIGHTS\n", fault_va) ;
		/*============================================================================================*/


		// we have normal page fault =============================================================
		faulted_env->pageFaultsCounter ++ ;

//				cprintf("[%08s] user PAGE fault va %08x\n", faulted_env->prog_name, fault_va);
//				cprintf("\nPage working set BEFORE fault handler...\n");
//				env_page_ws_print(faulted_env);
		//int ffb = sys_calculate_free_frames();

		if(isBufferingEnabled())
		{
			__page_fault_handler_with_buffering(faulted_env, fault_va);
		}
		else
		{
			page_fault_handler(faulted_env, fault_va);
		}

		//		cprintf("\nPage working set AFTER fault handler...\n");
		//		env_page_ws_print(faulted_env);
		//		int ffa = sys_calculate_free_frames();
		//		cprintf("fault handling @%x: difference in free frames (after - before = %d)\n", fault_va, ffa - ffb);
	}

	/*************************************************************/
	//Refresh the TLB cache
	tlbflush();
	/*************************************************************/
}


//=========================
// [2] TABLE FAULT HANDLER:
//=========================
void table_fault_handler(struct Env * curenv, uint32 fault_va)
{
	//panic("table_fault_handler() is not implemented yet...!!");
	//Check if it's a stack page
	uint32* ptr_table;
#if USE_KHEAP
	{
		ptr_table = create_page_table(curenv->env_page_directory, (uint32)fault_va);
	}
#else
	{
		__static_cpt(curenv->env_page_directory, (uint32)fault_va, &ptr_table);
	}
#endif
}

//=========================
// [3] PAGE FAULT HANDLER:
//=========================
/* Calculate the number of page faults according th the OPTIMAL replacement strategy
 * Given:
 * 	1. Initial Working Set List (that the process started with)
 * 	2. Max Working Set Size
 * 	3. Page References List (contains the stream of referenced VAs till the process finished)
 *
 * 	IMPORTANT: This function SHOULD NOT change any of the given lists
 */

struct PageRefElement *create_page_ref_ele(uint32 virtual_address) {
	assert(virtual_address >= 0 && virtual_address < USER_TOP);
	struct PageRefElement *page_ref_ele = kmalloc(sizeof(struct PageRefElement)) ;
	if (page_ref_ele == NULL)
	{
		panic("can't create a new PageRef element");
	}
	page_ref_ele->virtual_address = ROUNDDOWN(virtual_address, PAGE_SIZE);
	return page_ref_ele;
}

struct WorkingSetElement *find_in_ws_list(struct WS_List *ws_list, uint32 virtual_address) {
	struct WorkingSetElement *it_element = NULL;
	LIST_FOREACH_SAFE(it_element, ws_list, WorkingSetElement) {
		if (it_element->virtual_address == virtual_address) {
			return it_element;
		}
	}
	return NULL;
}

int remove_victim_optimal(struct PageRef_List *pageReferences, struct WS_List *ws_list, struct PageRefElement **start) {
	struct WorkingSetElement *it_element = LIST_FIRST(ws_list);
	struct WorkingSetElement *prev_element = NULL;
	int index = 0;
	int furthest = -1;
	bool bestCandidate = 0;
	while (it_element != NULL) {
		bestCandidate = 0;
		struct PageRefElement *it_ref_element = *start;
		index = 0;
		while (it_ref_element != NULL) {
			int size = LIST_SIZE(ws_list);
			if (it_ref_element->virtual_address == it_element->virtual_address) {
				if (index > furthest) {
					furthest = index;
					prev_element = it_element;
				}
				break;
			}
			index = index + 1;
			it_ref_element = LIST_NEXT(it_ref_element);
			if (it_ref_element == NULL) {
				bestCandidate = 1;
				break;
			}
		}

		if (bestCandidate == 1) {
			LIST_REMOVE(ws_list, it_element);
			return 0;
		}
		it_element = LIST_NEXT(it_element);
	}
	LIST_REMOVE(ws_list, prev_element);
	return 0;
}

int get_optimal_num_faults(struct WS_List *initWorkingSet, int maxWSSize, struct PageRef_List *pageReferences)
{
	//TODO: [PROJECT'25.IM#1] FAULT HANDLER II - #2 get_optimal_num_faults
	//Your code is here
	//Comment the following line
//	panic("get_optimal_num_faults() is not implemented yet...!!");
#if USE_KHEAP
	struct WS_List Temp_WS_List;
	LIST_INIT(&Temp_WS_List);
	if (LIST_EMPTY(pageReferences)) {
		return 0;
	}

	struct WorkingSetElement *it_element = NULL;
	LIST_FOREACH_SAFE(it_element, initWorkingSet, WorkingSetElement) {
		struct WorkingSetElement *new_element = env_page_ws_list_create_element(NULL, it_element->virtual_address);
		LIST_INSERT_TAIL(&Temp_WS_List, new_element);
	}

	int num_faults = 0;
	int size = 0;
	struct PageRefElement *it_element2 = LIST_FIRST(pageReferences);
	while (it_element2 != NULL) {
		size = LIST_SIZE(&Temp_WS_List);
		struct WorkingSetElement *isElement = find_in_ws_list(&Temp_WS_List, it_element2->virtual_address);
		if (isElement == NULL) {
			if (size >= maxWSSize) {
				remove_victim_optimal(pageReferences, &Temp_WS_List, &it_element2);
			}
			struct WorkingSetElement *new_element = env_page_ws_list_create_element(NULL, it_element2->virtual_address);
			LIST_INSERT_TAIL(&Temp_WS_List, new_element);
			num_faults = num_faults + 1;
		}
		it_element2 = LIST_NEXT(it_element2);
	}

	// Free Temp Working Set
	struct WorkingSetElement *it_element3 = LIST_FIRST(&Temp_WS_List);
	while (it_element3 != NULL) {
		struct WorkingSetElement *dummy = it_element3;
		it_element3 = LIST_NEXT(it_element3);
		LIST_REMOVE(&Temp_WS_List, dummy);
	}
	return num_faults;
#else
	panic("USE KHEAP = 0");
#endif
}

void page_fault_handler(struct Env *faulted_env, uint32 fault_va)
{
#if USE_KHEAP
	if (isPageReplacmentAlgorithmOPTIMAL())
	{
		//TODO: [PROJECT'25.IM#1] FAULT HANDLER II - #1 Optimal Reference Stream
		//Your code is here
		//Comment the following line
//		panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");

		struct WorkingSetElement *isElementFound = NULL;

		uint32 va = ROUNDDOWN(fault_va, PAGE_SIZE);

		if (LIST_EMPTY(&faulted_env->referenceStreamList)) {
			// Iterate Over The WS_List And Search For Current Faulted Page
			struct WorkingSetElement *it_element = NULL;
			LIST_FOREACH_SAFE(it_element, &faulted_env->page_WS_list, WorkingSetElement) {
				struct WorkingSetElement *new_ws_element = env_page_ws_list_create_element(faulted_env, it_element->virtual_address);
				LIST_INSERT_TAIL(&Curr_WS_List, new_ws_element);
			}
		}

		struct WorkingSetElement *it_element3 = LIST_FIRST(&Curr_WS_List);
		while (it_element3 != NULL) {
			if (va == it_element3->virtual_address) {
				isElementFound = it_element3;
				break;
			}
			it_element3 = LIST_NEXT(it_element3);
		}
		/*
		 * If Faulted Page Does Not Exist In Active WS:
		 * ---------------------------------------------
		 * -- Reset All Pages' Present Bit In WS List = 0
		 * -- Delete All Pages From WS List.
		 *
		 */

		uint32 *ptr_page_table = NULL;
		struct FrameInfo *frame = get_frame_info(faulted_env->env_page_directory, va, &ptr_page_table);

		// If The Frame Of That Page Does Not Exist => Create Frame Then Read The Page From Disk
		if (frame == NULL) {
			struct FrameInfo *new_frame = NULL;
			int resolve = allocate_frame(&new_frame);
			if (resolve != 0) {
				panic("Failed To Allocate A Frame!");
			}

			int permissions = PERM_PRESENT | PERM_WRITEABLE | PERM_USER;
			int result = map_frame(faulted_env->env_page_directory, new_frame, fault_va, permissions);
			if (result != 0) {
				panic("Failed To Map Frame!");
			}

			// If Page Is Not In Disk Then It's In Mem With PB = 0 => Set PB = 1
			int page_file = pf_read_env_page(faulted_env, (void*)va);
			if (page_file == E_PAGE_NOT_EXIST_IN_PF) {
				if (
					!(fault_va >= USER_HEAP_START && fault_va <= USER_HEAP_MAX) &&
					!(fault_va >= USTACKBOTTOM && fault_va <= USTACKTOP)
				) {
					env_exit();
				}
			}
		} else {
			pt_set_page_permissions(faulted_env->env_page_directory, fault_va, PERM_PRESENT, 0);
		}

		// If Page Does Not Exist In WS
		if (isElementFound == NULL) {
			// If WS Is Full => Delete All Its Pages & Set Its Pages' PB = 0
			uint32 ws_size = LIST_SIZE(&Curr_WS_List);
			if (ws_size >= faulted_env->page_WS_max_size) {
				struct WorkingSetElement *it_element_reset = NULL;
				LIST_FOREACH_SAFE(it_element_reset, &Curr_WS_List, WorkingSetElement) {
					pt_set_page_permissions(faulted_env->env_page_directory, it_element_reset->virtual_address, 0, PERM_PRESENT);
					LIST_REMOVE(&Curr_WS_List, it_element_reset);
				}
			}

			// Add Page To The WS With PB = 0
			struct WorkingSetElement *ws_element = env_page_ws_list_create_element(faulted_env, fault_va);
			LIST_INSERT_TAIL(&Curr_WS_List, ws_element);
		}
		// Add The Page To PageRefStreamList
		struct PageRefElement *p_ref_ele = create_page_ref_ele(va);
		LIST_INSERT_TAIL(&faulted_env->referenceStreamList, p_ref_ele);
	}
	else
	{
		struct WorkingSetElement *victimWSElement = NULL;
		uint32 wsSize = LIST_SIZE(&(faulted_env->page_WS_list));
		if(wsSize < (faulted_env->page_WS_max_size))
		{
			//TODO: [PROJECT'25.GM#3] FAULT HANDLER I - #3 placement
			//Your code is here
			//Comment the following line
			//panic("page_fault_handler().PLACEMENT is not implemented yet...!!");

			// Allocate Frame For The Faulted Page
			struct FrameInfo* frame = NULL;
			int ret = allocate_frame(&frame);

			// If Something Went Wrong (No Free Frames, ...etc)
			if (ret != 0) {
				panic("Failed Allocating The Frame!!");
			}

			// Set Permissions For The Frame (Exists In Memory | R/W | User Access)
			int permissions = PERM_PRESENT | PERM_WRITEABLE | PERM_USER;

			// Map The Frame To A Virtual Address
			int resolve = map_frame(faulted_env->env_page_directory, frame, ROUNDDOWN(fault_va, PAGE_SIZE), permissions);

			if (resolve != 0) {
				panic("Failed To Map The va To a Frame");
			}

			// Read Faulted Page From The Page File
			int page_file = pf_read_env_page(faulted_env, (void*)fault_va);

			// If Page Does Not Exist In Page File
			if (page_file == E_PAGE_NOT_EXIST_IN_PF) {
				// If It wasn't in User Heap Or User Stack (Not Dynamically Allocated In run-time)
				if (
					!(fault_va >= USER_HEAP_START && fault_va <= USER_HEAP_MAX) &&
					!(fault_va >= USTACKBOTTOM && fault_va <= USTACKTOP)
					) {
					unmap_frame(faulted_env->env_page_directory, ROUNDDOWN(fault_va, PAGE_SIZE));
					env_exit();
					return;
				}
			}

			// Create New WS Element
			struct WorkingSetElement* new_ws_element = env_page_ws_list_create_element(faulted_env, fault_va);

			// Insert The New WS At The End Of WS Page List
			// If The Faulted Page In WS Not Inserted At The Beginning
			if (faulted_env->page_last_WS_element != NULL) {
				struct WorkingSetElement *it_element3 = LIST_FIRST(&faulted_env->page_WS_list);
				while (it_element3->virtual_address != faulted_env->page_last_WS_element->virtual_address) {
					struct WorkingSetElement *dummy = it_element3;
					it_element3 = LIST_NEXT(it_element3);
					LIST_REMOVE(&faulted_env->page_WS_list, dummy);
					LIST_INSERT_TAIL(&faulted_env->page_WS_list, dummy);
				}
			}
			LIST_INSERT_TAIL(&faulted_env->page_WS_list, new_ws_element);

			/*
			 * Updating Last WS Element:
			 * --------------------------
			 * -- If The WS Is Full => Make The Last Element ptr = WS_LIST_FIRST (Oldest Element In WS_List)
			 * -- Else => Make The Last Element ptr = Null;
			*/
			if (LIST_SIZE(&faulted_env->page_WS_list) >= faulted_env->page_WS_max_size) {
				faulted_env->page_last_WS_element = LIST_FIRST(&faulted_env->page_WS_list);
			}
			else {
				faulted_env->page_last_WS_element = NULL;
			}
		}
		else
		{
			if (isPageReplacmentAlgorithmCLOCK())
			{
				//TODO: [PROJECT'25.IM#1] FAULT HANDLER II - #3 Clock Replacement
				//Your code is here
				//Comment the following line
//				panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");

				// Search For Page In WS
				uint32 va = ROUNDDOWN(fault_va, PAGE_SIZE);
				struct WorkingSetElement *isElementFound = NULL;
				struct WorkingSetElement *it_element = LIST_FIRST(&faulted_env->page_WS_list);
				while (it_element != NULL) {
					if (it_element->virtual_address == va) {
						isElementFound = it_element;
						break;
					}
					it_element = LIST_NEXT(it_element);
				}

				// If Page Does Not Exist In WS
				if (isElementFound == NULL) {
					uint32 *ptr_page_table = NULL;
					struct FrameInfo *frame = get_frame_info(faulted_env->env_page_directory, va, &ptr_page_table);

					// Allocate Frame For The Page
					if (frame == NULL) {
						struct FrameInfo *new_frame = NULL;
						int resolve = allocate_frame(&new_frame);
						if (resolve != 0) {
							panic("Failed To Allocate A Frame!");
						}

						int permissions = PERM_PRESENT | PERM_WRITEABLE | PERM_USER;
						int result = map_frame(faulted_env->env_page_directory, new_frame, va, permissions);
						if (result != 0) {
							panic("Failed To Map Frame!");
						}

						// If Page Is Not In Disk And It's Not In Stack Or Heap
						int page_file = pf_read_env_page(faulted_env, (void*)fault_va);
						if (page_file == E_PAGE_NOT_EXIST_IN_PF) {
							if (
								!(fault_va >= USER_HEAP_START && fault_va <= USER_HEAP_MAX) &&
								!(fault_va >= USTACKBOTTOM && fault_va <= USTACKTOP)
							) {
								unmap_frame(faulted_env->env_page_directory, va);
								env_exit();
								return;
							}
						}
					}

					// If WS Is Full
					struct WorkingSetElement *new_element = env_page_ws_list_create_element(faulted_env, va);
					int wsSize = LIST_SIZE(&faulted_env->page_WS_list);
					if (wsSize >= faulted_env->page_WS_max_size) {
						struct WorkingSetElement *it_element2 = faulted_env->page_last_WS_element;
						while (1 == 1) {
							// If Used Bit Is 1 => Set It To 0 And Continue
							int permission = pt_get_page_permissions(faulted_env->env_page_directory, it_element2->virtual_address);
							if ((permission & PERM_USED) == PERM_USED) {
								pt_set_page_permissions(faulted_env->env_page_directory, it_element2->virtual_address, 0, PERM_USED);
							} else {
								// Add The Page In WS
								pt_set_page_permissions(faulted_env->env_page_directory, new_element->virtual_address, PERM_USED, 0);
								LIST_INSERT_AFTER(&faulted_env->page_WS_list, it_element2, new_element);
								uint32 virtual_address = it_element2->virtual_address;

								// Remove Victim
								LIST_REMOVE(&faulted_env->page_WS_list, it_element2);

								// Get Frame Info For The Faulted Page
								uint32 *page_table = NULL;
								struct FrameInfo *curr_frame = get_frame_info(faulted_env->env_page_directory, virtual_address, &page_table);

								// If Page Is Modified => If New -> Create and Save In Disk | Else -> Update In Disk
								if ((permission & PERM_MODIFIED) == PERM_MODIFIED) {
									pf_update_env_page(faulted_env, virtual_address, curr_frame);
								}
								unmap_frame(faulted_env->env_page_directory, virtual_address);

								faulted_env->page_last_WS_element = LIST_NEXT(new_element);
								if (faulted_env->page_last_WS_element == NULL) {
									faulted_env->page_last_WS_element = LIST_FIRST(&faulted_env->page_WS_list);
								}
								break;
							}
							it_element2 = LIST_NEXT(it_element2);
							if (it_element2 == NULL) {
								it_element2 = LIST_FIRST(&faulted_env->page_WS_list);
							}
						}
					}
				} else {
					// If Faulted Page Exists In WS => If Used Bit = 0 ? => Set It To 1
					int permissions = pt_get_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address);
					if ((permissions & PERM_USED) != PERM_USED) {
						pt_set_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address, PERM_USED, 0);
					}
				}
			}
			else if (isPageReplacmentAlgorithmLRU(PG_REP_LRU_TIME_APPROX))
			{
				//TODO: [PROJECT'25.IM#6] FAULT HANDLER II - #2 LRU Aging Replacement
				//Your code is here
				//Comment the following line
//				panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");
				uint32 faulted_va_rounded = ROUNDDOWN(fault_va, PAGE_SIZE);
				uint32 working_set_Size = LIST_SIZE(&faulted_env->page_WS_list);

				// Check if element exists in WS
				struct WorkingSetElement *isElementFound = NULL;
				struct WorkingSetElement *it_element = LIST_FIRST(&faulted_env->page_WS_list);
				while (it_element != NULL) {
					if (it_element->virtual_address == faulted_va_rounded) {
						isElementFound = it_element;
						break;
					}
					it_element = LIST_NEXT(it_element);
				}

				if (isElementFound == NULL) {
					if(working_set_Size >= faulted_env->page_WS_max_size) {
						// === REPLACEMENT ===
						struct WorkingSetElement *current = NULL;
						struct WorkingSetElement *chosen_victim = NULL;
						uint32 value = 0xFFFFFFFF;  // Start with max value, not 0x80000000

						LIST_FOREACH(current, &(faulted_env->page_WS_list)) {
							if(current->time_stamp < value) {
								value = current->time_stamp;
								chosen_victim = current;
							}
						}

						if (chosen_victim == NULL) {
							panic("chosen victim is NULL");
						}

						// Check if victim is modified
						uint32 permissions_set_to_victim_page = pt_get_page_permissions(faulted_env->env_page_directory, chosen_victim->virtual_address);
						if (permissions_set_to_victim_page & PERM_MODIFIED) {
							uint32 *ptr_page_table = NULL;
							struct FrameInfo* frame_chosen_victim_was_using = get_frame_info(faulted_env->env_page_directory, chosen_victim->virtual_address, &ptr_page_table);

							if(frame_chosen_victim_was_using != NULL) {
								pf_update_env_page(faulted_env, chosen_victim->virtual_address, frame_chosen_victim_was_using);
							}
						}

						// Unmap and remove victim
						unmap_frame(faulted_env->env_page_directory, chosen_victim->virtual_address);
						LIST_REMOVE(&(faulted_env->page_WS_list), chosen_victim);
						kfree(chosen_victim);
					}

					// === NOW DO PLACEMENT (whether we removed victim or WS wasn't full) ===

					// Allocate Frame For The Faulted Page
					struct FrameInfo* frame = NULL;
					int ret = allocate_frame(&frame);

					if (ret != 0) {
						panic("Failed Allocating The Frame!!");
					}

					// Set Permissions For The Frame
					int permissions = PERM_PRESENT | PERM_WRITEABLE | PERM_USER;

					// Map The Frame To Virtual Address
					int resolve = map_frame(faulted_env->env_page_directory, frame, faulted_va_rounded, permissions);

					if (resolve != 0) {
						panic("Failed To Map The va To a Frame");
					}

					// Read Faulted Page From The Page File
					int page_file = pf_read_env_page(faulted_env, (void*)faulted_va_rounded);

					// If Page Does Not Exist In Page File
					if (page_file == E_PAGE_NOT_EXIST_IN_PF) {
						// Check if it's in heap or stack
						if (
							(faulted_va_rounded >= USER_HEAP_START && faulted_va_rounded < USER_HEAP_MAX) ||
							(faulted_va_rounded >= USTACKBOTTOM && faulted_va_rounded < USTACKTOP)
							) {
							memset((void*)faulted_va_rounded, 0, PAGE_SIZE);
						} else {
							unmap_frame(faulted_env->env_page_directory, faulted_va_rounded);
							env_exit();
							return;
						}
					}

					// Create New WS Element
					struct WorkingSetElement* new_ws_element = env_page_ws_list_create_element(faulted_env, faulted_va_rounded);
					LIST_INSERT_TAIL(&(faulted_env->page_WS_list), new_ws_element);
				} else {
					// If Faulted Page Exists In WS => Set Used Bit
					int permissions = pt_get_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address);
					if ((permissions & PERM_USED) != PERM_USED) {
						pt_set_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address, PERM_USED, 0);
					}
				}
			}
			else if (isPageReplacmentAlgorithmModifiedCLOCK())
			{
				//TODO: [PROJECT'25.IM#6] FAULT HANDLER II - #3 Modified Clock Replacement
				//Your code is here
				//Comment the following line
//				panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");

				// Search For Page In WS
				uint32 va = ROUNDDOWN(fault_va, PAGE_SIZE);
				struct WorkingSetElement *isElementFound = NULL;
				struct WorkingSetElement *it_element = LIST_FIRST(&faulted_env->page_WS_list);
				while (it_element != NULL) {
					if (it_element->virtual_address == va) {
						isElementFound = it_element;
						break;
					}
					it_element = LIST_NEXT(it_element);
				}

				// If Page Does Not Exist In WS
				if (isElementFound == NULL) {
					uint32 *ptr_page_table = NULL;
					struct FrameInfo *frame = get_frame_info(faulted_env->env_page_directory, va, &ptr_page_table);

					// Allocate Frame For The Page
					if (frame == NULL) {
						struct FrameInfo *new_frame = NULL;
						int resolve = allocate_frame(&new_frame);
						if (resolve != 0) {
							panic("Failed To Allocate A Frame!");
						}

						int permissions = PERM_PRESENT | PERM_WRITEABLE | PERM_USER;
						int result = map_frame(faulted_env->env_page_directory, new_frame, va, permissions);
						if (result != 0) {
							panic("Failed To Map Frame!");
						}

						// If Page Is Not In Disk And It's Not In Stack Or Heap
						int page_file = pf_read_env_page(faulted_env, (void*)fault_va);
						if (page_file == E_PAGE_NOT_EXIST_IN_PF) {
							if (
								!(fault_va >= USER_HEAP_START && fault_va <= USER_HEAP_MAX) &&
								!(fault_va >= USTACKBOTTOM && fault_va <= USTACKTOP)
							) {
								unmap_frame(faulted_env->env_page_directory, va);
								env_exit();
							}
						}
					}

					// If WS Is Full
					struct WorkingSetElement *new_element = env_page_ws_list_create_element(faulted_env, va);
					int wsSize = LIST_SIZE(&faulted_env->page_WS_list);
					if (wsSize >= faulted_env->page_WS_max_size) {
						Clock currentClock = MODIFIED;
						while (currentClock != NONE) {
							if (currentClock == MODIFIED) {
								struct WorkingSetElement *temp_element = faulted_env->page_last_WS_element;
								do {
									int permission = pt_get_page_permissions(faulted_env->env_page_directory, temp_element->virtual_address);
									if (
										((permission & PERM_USED) != PERM_USED) &&
										((permission & PERM_MODIFIED) != PERM_MODIFIED)
									) {
										// Add The Page In WS
										pt_set_page_permissions(faulted_env->env_page_directory, new_element->virtual_address, PERM_USED, 0);
										LIST_INSERT_AFTER(&faulted_env->page_WS_list, temp_element, new_element);
										uint32 virtual_address = temp_element->virtual_address;

										// Remove Victim
										LIST_REMOVE(&faulted_env->page_WS_list, temp_element);

										// Remove Frame From Memory
										unmap_frame(faulted_env->env_page_directory, virtual_address);

										faulted_env->page_last_WS_element = LIST_NEXT(new_element);
										if (faulted_env->page_last_WS_element == NULL) {
											faulted_env->page_last_WS_element = LIST_FIRST(&faulted_env->page_WS_list);
										}
										currentClock = NONE;
										break;
									}
									temp_element = LIST_NEXT(temp_element);
									if (temp_element == NULL) {
										temp_element = LIST_FIRST(&faulted_env->page_WS_list);
									}
								} while (temp_element != faulted_env->page_last_WS_element);
								if (currentClock == MODIFIED) {
									currentClock = NORMAL;
								}
							} else if (currentClock == NORMAL) {
								struct WorkingSetElement *temp_element = faulted_env->page_last_WS_element;
								bool isFirstTime = 1;
								while (temp_element != faulted_env->page_last_WS_element || isFirstTime) {
									int permission = pt_get_page_permissions(faulted_env->env_page_directory, temp_element->virtual_address);
									if ((permission & PERM_USED) == PERM_USED) {
										pt_set_page_permissions(faulted_env->env_page_directory, temp_element->virtual_address, 0, PERM_USED);
									} else {
										// Add The Page In WS
										pt_set_page_permissions(faulted_env->env_page_directory, new_element->virtual_address, PERM_USED, 0);
										LIST_INSERT_AFTER(&faulted_env->page_WS_list, temp_element, new_element);
										uint32 virtual_address = temp_element->virtual_address;

										// Remove Victim
										LIST_REMOVE(&faulted_env->page_WS_list, temp_element);

										// Get Frame Info For The Faulted Page
										uint32 *page_table = NULL;
										struct FrameInfo *curr_frame = get_frame_info(faulted_env->env_page_directory, virtual_address, &page_table);

										// If Page Is Modified => If New -> Create and Save In Disk | Else -> Update In Disk
										if ((permission & PERM_MODIFIED) == PERM_MODIFIED) {
											pf_update_env_page(faulted_env, virtual_address, curr_frame);
										}

										// Remove Frame From Memory
										unmap_frame(faulted_env->env_page_directory, virtual_address);

										faulted_env->page_last_WS_element = LIST_NEXT(new_element);
										if (faulted_env->page_last_WS_element == NULL) {
											faulted_env->page_last_WS_element = LIST_FIRST(&faulted_env->page_WS_list);
										}
										currentClock = NONE;
										break;
									}
									temp_element = LIST_NEXT(temp_element);
									if (temp_element == NULL) {
										temp_element = LIST_FIRST(&faulted_env->page_WS_list);
									}
									isFirstTime = 0;
								}
								if (currentClock == NORMAL) {
									currentClock = MODIFIED;
								}
							}
						}
					}
				} else {
					// If Faulted Page Exists In WS => If Used Bit = 0 ? => Set It To 1
					int permissions = pt_get_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address);
					if ((permissions & PERM_USED) != PERM_USED) {
						pt_set_page_permissions(faulted_env->env_page_directory, isElementFound->virtual_address, PERM_USED, 0);
					}
				}

			}
		}
	}
#endif
}
void __page_fault_handler_with_buffering(struct Env * curenv, uint32 fault_va)
{
	panic("this function is not required...!!");
}
