CXX = g++
CXXFLAGS = -I/opt/homebrew/include -std=c++11 -Wall -O2 -g
all:proxy client lru_test
proxy:proxy.cpp
	$(CXX) $(CXXFLAGS) proxy.cpp -o proxy 

client:client.cpp
	$(CXX) $(CXXFLAGS) client.cpp -o client
lru_test:test_lruCache.cpp
	$(CXX) $(CXXFLAGS) test_lruCache.cpp -o lru_test

clean:
	rm ./client ./proxy ./lru_test