// Kernel-level Semaphore

#include "inc/types.h"
#include "inc/x86.h"
#include "inc/memlayout.h"
#include "inc/mmu.h"
#include "inc/environment_definitions.h"
#include "inc/assert.h"
#include "inc/string.h"
#include "ksemaphore.h"
#include "channel.h"
#include "../cpu/cpu.h"
#include "../proc/user_environment.h"

void init_ksemaphore(struct ksemaphore *ksem, int value, char *name)
{
	init_channel(&(ksem->chan), "ksemaphore channel");
	init_kspinlock(&(ksem->lk), "lock of ksemaphore");
	strcpy(ksem->name, name);
	ksem->count = value;
    cprintf("KSEM INIT name=%s initial_count=%d\n", name, value);

}

void wait_ksemaphore(struct ksemaphore *ksem)
{	//protect the shared variable
	acquire_kspinlock(&(ksem->lk));

	//decrement the value
	ksem->count--;

	//if value <0-->process is blocked
	if(ksem->count<0)
	{
		sleep(&(ksem->chan),&(ksem->lk));
	}
	//else --> process continues
	release_kspinlock(&(ksem->lk));

	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #6 SEMAPHORE - wait_ksemaphore
	//Your code is here
	//Comment the following line
	//panic("wait_ksemaphore() is not implemented yet...!!");

}

void signal_ksemaphore(struct ksemaphore *ksem)
{
	//prtect the sharedvariable
	acquire_kspinlock(&(ksem->lk));


	//Increments the value
	ksem->count++;
	//if value <=0-->unblock a process
	if(ksem->count<=0)
	{

//(make it ready)(el process el ala wesh el queue w te7awlha la ready) unwise sleeplock that wake them all
		wakeup_one(&(ksem->chan));
	}



	release_kspinlock(&(ksem->lk));

	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #7 SEMAPHORE - signal_ksemaphore
	//Your code is here
	//Comment the following line
	//panic("signal_ksemaphore() is not implemented yet...!!");

}


