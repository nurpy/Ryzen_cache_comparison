all:
	g++ perf.cpp -std=c++23
	sudo setcap cap_sys_nice+ep a.out
	./a.out
