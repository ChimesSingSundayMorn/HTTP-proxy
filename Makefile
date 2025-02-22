CXX = g++
CXXFLAGS = -I/opt/homebrew/include -std=c++11 -Wall -O2 -g
all:proxy client
proxy:proxy.cpp
	$(CXX) $(CXXFLAGS) proxy.cpp -o proxy 

client:client.cpp
	$(CXX) $(CXXFLAGS) client.cpp -o client

clean:
	rm ./client ./proxy