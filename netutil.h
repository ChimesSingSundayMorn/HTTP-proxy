#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string>
#include<netdb.h>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/asio.hpp>
#define BUFFER_SIZE 10e6
using namespace std;
namespace beast = boost::beast;
namespace http = beast::http;
namespace asio = boost::asio;
int connect_to_server(string server_ip, int server_port)
{
    struct sockaddr_in server_addr;
    //get ip by hostname
    struct hostent *host = gethostbyname(server_ip.c_str());
    if (host == nullptr)
    {
        cerr << "Error: failed to resolve hostname" << endl;
        return 1;
    }
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, host->h_addr_list[0], ip, sizeof(ip));
    // create socket
    int to_server_fd = socket(AF_INET, SOCK_STREAM, 0);
    
    if (to_server_fd < 0)
    {
        perror("Socket failed");
        exit(EXIT_FAILURE);
    }

    // connect to server
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(server_port);
    inet_pton(AF_INET,ip, &server_addr.sin_addr);

    if (::connect(to_server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
    {
        cerr << "Connection failed" << endl;
        ::close(to_server_fd);
        exit(EXIT_FAILURE);
    }
    return to_server_fd;
}

http::request<http::string_body> parse_http_req (const string & request_data) {
    http::request_parser<http::string_body> parser;
    beast::error_code ec;
    parser.put(asio::buffer(request_data), ec);
    cout << request_data;
    if (ec) {
        throw std::runtime_error("Failed to parse HTTP request: " + ec.message());
    }
    return parser.release();
}
int send_http_request(int to_server_fd, const http::request<http::string_body> &req){
    std::ostringstream oss;
    oss << req;
    std::string req_str = oss.str();
    // cout << "size 1 : " << req_str.length() << endl;
    int status = send(to_server_fd,req_str.data(),req_str.length(),0);
    if(status < 0){
        std::cerr << "send http request to server failed" << endl;
        return -1;
    }
    return 0;
}

// overload
int send_http_request(int to_server_fd, const string &req) {
    int status = send(to_server_fd,req.data(),req.length(),0);
    if(status < 0){
        std::cerr << "send http request to server failed" << endl;
        return -1;
    }
    return 0;
}

/**
 * receive an http response from receive_fd
 * return value: status
 * get response from parameter "response"
 */
int recv_http_response(int receive_fd, string &response){
    vector<char> request_buffer(BUFFER_SIZE, 0);
    int status = recv(receive_fd, request_buffer.data(), BUFFER_SIZE, 0);
    if (status < 0)
    {
        // receive error
        std::cerr << "Error: proxy receive failed" << endl;
        return -1;
    }
    // connection is closed
    else if (status == 0)
    {
        cerr << "recv_http_response error" << endl;
        std::cerr << "Client disconnected (fd: " << receive_fd << ")"
                  << std::endl;
        return 0;
    }
    // cout << "length of response 2: " << status << endl;
    response = string(request_buffer.begin(),request_buffer.begin() + status);
    return status;
}

int recv_http_request(int receive_fd, string &request){
    vector<char> request_buffer(BUFFER_SIZE, 0);
    int status = recv(receive_fd, request_buffer.data(), BUFFER_SIZE, 0);
    if (status < 0)
    {
        // receive error
        std::cerr << "Error: proxy receive failed" << endl;
        return -1;
    }
    // connection is closed
    else if (status == 0)
    {
        cerr << "recv_http_request error" << endl;
        std::cerr << "Client disconnected (fd: " << receive_fd << ")"
                  << std::endl;
        return 0;
    }
    // cout << "length of response 2: " << status << endl;
    request = string(request_buffer.begin(),request_buffer.begin() + status);
    return status;
}

int send_http_response(int which_fd,const string &response){
    int status = send(which_fd,response.data(),response.length(),0);
    if(status < 0){
        std::cerr << "send http request to server failed" << endl;
        return -1;
    }
    return 0;
}
void forward_data(int from_fd, int to_fd) {
    char buffer[4096];
    while (true) {
        int bytes_received = recv(from_fd, buffer, sizeof(buffer), 0);
        if (bytes_received <= 0) {
            break;  // 连接关闭或出错
        }
        send(to_fd, buffer, bytes_received, 0);
    }
}


