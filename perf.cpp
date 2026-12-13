
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include <atomic>
#include <chrono>
#include <print>


class Timer{

private:
	using Clock = std::chrono::steady_clock;
	using Second = std::chrono::duration<double, std::ratio<1>>;
	
	std::chrono::time_point<Clock> m_time{Clock::now()}; 


public:

	void reset(){
		m_time = Clock::now();
	}
	double time_elapsed() const {
		std::chrono::duration<double> n =  (std::chrono::duration_cast<Second>(Clock::now() - m_time));
		return n.count();
	}
};


alignas(64) std::atomic<int> message{0};
alignas(64) std::atomic<int> thread_created{0};
constexpr int ITER_CNT{10000000};
constexpr int THREAD_CNT{2};
constexpr int CORES[THREAD_CNT] = {1, 6};



void *rt_worker(void *arg) {
    
    
    int core{0};
    /* Confirm which core we're on */
    cpu_set_t actual;
    pthread_getaffinity_np(pthread_self(), sizeof(cpu_set_t), &actual);
    for (int c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &actual)){
            printf("[worker] running on core %d\n", c); core=c;
	}
    }

    //wait until all threads have been pinned to a core
    thread_created.fetch_add(1,std::memory_order_relaxed);
    while(thread_created.load() < THREAD_CNT);

    /* Real work goes here */
    for(int n{0} ; n < ITER_CNT ; n += 1)
	{
		while(message.load() == 1); // exits when the value has been changed
		message.store(1, std::memory_order_release); //changes the value back to 1
	}
    printf("[worker] doing real-time work... %d\n",core);
    return NULL;
}

void *rt_worker2(void *arg) {
    /* Confirm which core we're on */

    int core{0};
    int cache_num = *((int*) arg);
    free(arg);
    cpu_set_t actual;
    pthread_getaffinity_np(pthread_self(), sizeof(cpu_set_t), &actual);
    for (int c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &actual)){
            printf("[worker] running on core %d\n", c); core =c;
	}
    }

    thread_created.fetch_add(1,std::memory_order_relaxed);
    while(thread_created.load() < THREAD_CNT);
    Timer time{};

    /* Real work goes here */
    for(int n{0} ; n < ITER_CNT ; n += 1)
	{
		while(message.load() == cache_num); // exits when the value has been changed
		message.store(cache_num, std::memory_order_release); //changes the value back to 0
	}

    printf("[worker] doing real-time work... %d\n",core);
    std::print("{}",time.time_elapsed());
    return NULL;
}


int run_test(){

    pthread_t tid[THREAD_CNT];
    cpu_set_t cpuset[THREAD_CNT];
    pthread_attr_t attr;
    struct sched_param param;

    /* 1. Initialise attribute */
    pthread_attr_init(&attr);

    /* 2. Set SCHED_FIFO + explicit scheduling */
    pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);

    /* 3. Set priority to 80 (leave room above for panic handlers) */
    param.sched_priority = 80;
    pthread_attr_setschedparam(&attr, &param);

    /* 4. Pin to core 1 */

    printf("Created threads done\n");
    for (int i = 0; i < THREAD_CNT; i++) {
        cpu_set_t cpus;
        CPU_ZERO(&cpus);
        CPU_SET(CORES[i], &cpus);
        pthread_attr_setaffinity_np(&attr, sizeof(cpus), &cpus);


	int ret{};
	int* cache_val = (int*) malloc( sizeof(int) );
	*cache_val = 0;
	if( i == 0){ret = pthread_create(&tid[i], &attr, rt_worker, NULL);}
	if( i == 1){ret = pthread_create(&tid[i], &attr, rt_worker2, cache_val);}
        if (ret != 0) {
		fprintf(stderr, "pthread_create: %s\n", strerror(ret));
		return 1;
        }
        //pthread_create(&tid[i], &attr, rt_worker, NULL);
    }




//    /* 4. Pin to core 1 */
//    CPU_ZERO(&cpuset);
//    CPU_SET(1, &cpuset);
//    pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
//
//    /* 4. Pin to core 2 */
//    CPU_ZERO(&cpuset);
//    CPU_SET(2, &cpuset);
//    pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);

    /* 5. Create thread */
    //ret = pthread_create(&tid, &attr, rt_worker, NULL);
    pthread_attr_destroy(&attr);

    /* 6. Join — wait for thread to finish and free its resources */
    for (int i = 0; i < THREAD_CNT; i++) {
	    pthread_join(tid[i], NULL);
    }
    printf("[main] thread done\n");
    
    return 0;

}

int main(void) {
run_test();




return 0;
}

int main2(void) {
    pthread_t tid[THREAD_CNT];
    cpu_set_t cpuset[THREAD_CNT];
    pthread_attr_t attr;
    struct sched_param param;

    /* 1. Initialise attribute */
    pthread_attr_init(&attr);

    /* 2. Set SCHED_FIFO + explicit scheduling */
    pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);

    /* 3. Set priority to 80 (leave room above for panic handlers) */
    param.sched_priority = 80;
    pthread_attr_setschedparam(&attr, &param);

    /* 4. Pin to core 1 */

    printf("Created threads done\n");
    for (int i = 0; i < THREAD_CNT; i++) {
        cpu_set_t cpus;
        CPU_ZERO(&cpus);
        CPU_SET(CORES[i], &cpus);
        pthread_attr_setaffinity_np(&attr, sizeof(cpus), &cpus);


	int ret;
	if( i == 0){ret = pthread_create(&tid[i], &attr, rt_worker, NULL);}
	if( i == 1){ret = pthread_create(&tid[i], &attr, rt_worker2, NULL);}
        if (ret != 0) {
		fprintf(stderr, "pthread_create: %s\n", strerror(ret));
		return 1;
        }
        //pthread_create(&tid[i], &attr, rt_worker, NULL);
    }




//    /* 4. Pin to core 1 */
//    CPU_ZERO(&cpuset);
//    CPU_SET(1, &cpuset);
//    pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
//
//    /* 4. Pin to core 2 */
//    CPU_ZERO(&cpuset);
//    CPU_SET(2, &cpuset);
//    pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);

    /* 5. Create thread */
    //ret = pthread_create(&tid, &attr, rt_worker, NULL);
    pthread_attr_destroy(&attr);

    /* 6. Join — wait for thread to finish and free its resources */
    for (int i = 0; i < THREAD_CNT; i++) {
	    pthread_join(tid[i], NULL);
    }
    printf("[main] thread done\n");
    
    return 0;
}
