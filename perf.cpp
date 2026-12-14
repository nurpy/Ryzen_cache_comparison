
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include<iostream>

#include <atomic>
#include <chrono>
#include <print>
#include <numeric> 
#include <fstream>
#include <vector>
#include <string>


#include "parse_sys_info.hpp"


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


struct thread_args{
int cache_val;
int thread_cnt;
};



alignas(64) std::atomic<int> message{0};
alignas(64) std::atomic<int> thread_created{0};
constexpr int ITER_CNT{1000000};


void writeCSV(const std::string& filename,
              const std::vector<std::vector<std::string>>& data) {
    std::ofstream file(filename);
    for (const auto& row : data) {
        for (size_t i = 0; i < row.size(); ++i) {
            file << row[i];
            if (i != row.size() - 1) file << ","; // no trailing comma
        }
        file << "\n";
    }
}


void *rt_worker2(void *arg) {
    /* Confirm which core we're on */

    int core{0};
    //int cache_num = *((int*) arg);
    struct thread_args thread_vals = *((struct thread_args*) arg);
    int THREAD_CNT = thread_vals.thread_cnt;
    int cache_num = thread_vals.cache_val;
    int thread_val = (cache_num + 1) % THREAD_CNT;
    free(arg);
    cpu_set_t actual;

    pthread_getaffinity_np(pthread_self(), sizeof(cpu_set_t), &actual);
    for (int c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &actual)){
            //printf("[worker] running on core %d\n", c);
		core=c;
	}
    }

    thread_created.fetch_add(1,std::memory_order_relaxed);
    while(thread_created.load() < THREAD_CNT);
    Timer time{};

    /* Real work goes here */
    for(int n{0} ; n < ITER_CNT ; n += 1)
	{
		while(message.load() != cache_num); // exits when the value has been changed
		message.store(thread_val, std::memory_order_release); //changes the value back to 0
	}

    double time_elapsed  = time.time_elapsed();
//    printf("[worker] doing real-time work... %d\n",core);
//    std::print("time elapse: {}\n",time_elapsed);
    return new double(time_elapsed);
}


double run_test(int THREAD_CNT, std::vector<int> &CORES){

//    pthread_t tid[THREAD_CNT];
//    cpu_set_t cpuset[THREAD_CNT];
    std::vector<pthread_t> tid(THREAD_CNT);
    std::vector<cpu_set_t> cpuset(THREAD_CNT);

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

    //printf("Created threads done\n");
    for (int i = 0; i < THREAD_CNT; i++) {
        cpu_set_t cpus;
        CPU_ZERO(&cpus);
        CPU_SET(CORES[i], &cpus);
        pthread_attr_setaffinity_np(&attr, sizeof(cpus), &cpus);


	int ret{};
	//int* cache_val = (int*) malloc( sizeof(int) );
	//*cache_val = i;
	struct thread_args* thread_arguments = (struct thread_args*) malloc( sizeof(struct thread_args) );
	thread_arguments->cache_val =i;
	thread_arguments->thread_cnt =THREAD_CNT;

	ret = pthread_create(&tid[i], &attr, rt_worker2, thread_arguments);
        if (ret != 0) {
		fprintf(stderr, "pthread_create: %s\n", strerror(ret));
		return {};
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
    std::vector<double> thread_times{};

    for (int i = 0; i < THREAD_CNT; i++) {
	    void* retval = nullptr;
	    pthread_join(tid[i], &retval);
	    std::unique_ptr<double> thread_time(static_cast<double*>(retval));
	    thread_times.push_back(*thread_time);
    }
    //printf("[main] thread done\n"); //this needs to run for the code to run
    double avg_time = std::accumulate(thread_times.begin(),thread_times.end(),0.0); 
    avg_time = avg_time/thread_times.size(); 
    
    return avg_time;

}

int main(void) {


/*
    std::string output = run_command("lscpu -e");


    auto map = parse_cpus(output);
	std::print("finished\n");
    map.erase(0);
    for(const auto& [key, val] : map ){
	for(const auto& arr : val) { 
		const auto& [x,y] = arr;
		std::cout << key << " " << x << " " << y << "\n";
	}
}
*/


/*
for(int i = 1 ; i < 24 ; i++){

for(int j = 1 ; j < 24 ; j++){

if (i==j || i == 11 || j == 11)
	continue;
std::vector<int> CORES_t{i,j};
int THREAD_CNT_t{2};
double time = run_test(THREAD_CNT_t,CORES_t);
time += run_test(THREAD_CNT_t,CORES_t);
time += run_test(THREAD_CNT_t,CORES_t);

std::print("The average of the time for the test {} {}  is {}\n",i,j,time/3.0);

}
}
*/

//std::vector<int> CORES_t{1,2,3,4,5,12,13,14,15,16,17};
//std::vector<int> CORES_t{6,7,8,9,10,18,19,20,21,22,23};
//these two take the same amount of time
//std::vector<int> CORES_t{1,2,3,4,5,6,7,8,9,10,12,13,14,15,16,17,18,19,20,21,22,23};
std::vector<int> CORES_t{1,2,3,4,5,12,13,14,15,16,17,6,7,8,9,10,18,19,20,21,22,23};
//std::vector<int> CORES_t{1,6,2,7,3,8,4,9,5,10,12,18,13,19,14,20,15,21,16,22,17,23};
//these two do not
int THREAD_CNT_t{22};
double time = run_test(THREAD_CNT_t,CORES_t);
time += run_test(THREAD_CNT_t,CORES_t);
time += run_test(THREAD_CNT_t,CORES_t);
std::print("The total time take for multicore test was {}\n",time/3.0);


//CORES_t = {1,2,3,4,5,6,7,8,9};
//run_test(THREAD_CNT_t,CORES_t);




return 0;
}

