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
        perror("Connect failed");
        ::close(to_server_fd);
        exit(EXIT_FAILURE);
    }
    return to_server_fd;
}

http::request<http::string_body> parse_http_req (const string & request_data) {
    http::request_parser<http::string_body> parser;
    beast::error_code ec;
    parser.put(asio::buffer(request_data), ec);
    if (ec) {
        throw std::runtime_error("Failed to parse HTTP request: " + ec.message());
    }
    return parser.release();
}
