cpu:
	g++ perf.cpp parse_sys_info.cpp -std=c++23
	sudo setcap cap_sys_nice+ep a.out
	./a.out


gpu:
	taskset -c 11 ./gpu_dma both 30 256

nvme:
	sudo ./nvme_sweep.sh 

