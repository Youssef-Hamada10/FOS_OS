/*
 * channel.c
 *
 *  Created on: Sep 22, 2024
 *      Author: HP
 */
#include "channel.h"
#include <kern/proc/user_environment.h>
#include <kern/cpu/sched.h>
#include <inc/string.h>
#include <inc/disk.h>

//===============================
// 1) INITIALIZE THE CHANNEL:
//===============================
// initialize its lock & queue
void init_channel(struct Channel *chan, char *name)
{
	strcpy(chan->name, name);
	init_queue(&(chan->queue));
}

//===============================
// 2) SLEEP ON A GIVEN CHANNEL:
//===============================
// Atomically release lock and sleep on chan.
// Reacquires lock when awakened.
// Ref: xv6-x86 OS code
void sleep(struct Channel *chan, struct kspinlock* lk)
{
	struct Env *current_running=get_cpu_proc();//get the current running process
	if(current_running==NULL)
		panic("no process");

	if(!holding_kspinlock(lk))
		panic("Must have the spinlock");

	acquire_kspinlock(&ProcessQueues.qlock);//protect queue using qlock

	enqueue(&chan->queue,current_running);//add the current process to the blocked queue inside channel


	current_running->env_status=ENV_BLOCKED;//make the status blocked

	release_kspinlock(lk);//release the gaurd
	sched();//context switching
	release_kspinlock(&ProcessQueues.qlock);//release the queue lock

	acquire_kspinlock(lk);


	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #1 CHANNEL - sleep
	//Your code is here
	//Comment the following line
	//panic("sleep() is not implemented yet...!!");
}

//==================================================
// 3) WAKEUP ONE BLOCKED PROCESS ON A GIVEN CHANNEL:
//==================================================
// Wake up ONE process sleeping on chan.
// The qlock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes
void wakeup_one(struct Channel *chan)
{
	acquire_kspinlock(&ProcessQueues.qlock);//protect the queue
	struct Env *waiting_process=dequeue(&(chan->queue));//
	if (waiting_process!=NULL){
		waiting_process->env_status=ENV_READY;
		sched_insert_ready(waiting_process);
	}
	release_kspinlock(&ProcessQueues.qlock);

	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #2 CHANNEL - wakeup_one
	//Your code is here
	//Comment the following line
	//panic("wakeup_one() is not implemented yet...!!");
}

//====================================================
// 4) WAKEUP ALL BLOCKED PROCESSES ON A GIVEN CHANNEL:
//====================================================
// Wake up all processes sleeping on chan.
// The queues lock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes

void wakeup_all(struct Channel *chan)
{
	acquire_kspinlock(&ProcessQueues.qlock);
	while(queue_size(&(chan->queue)) > 0)
	{
		struct Env *waiting_process=dequeue(&(chan->queue));
		waiting_process->env_status=ENV_READY;
		sched_insert_ready(waiting_process);
	}
	release_kspinlock(&ProcessQueues.qlock);
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #3 CHANNEL - wakeup_all
	//Your code is here
	//Comment the following line
	//panic("wakeup_all() is not implemented yet...!!");
}
