#include "proxy.h"
#include <thread>
#include "netutil.h"
#define BUFFER_SIZE 10e6
static int request_uid = 0;
namespace beast = boost::beast;
namespace http = beast::http;
namespace asio = boost::asio;
void proxy::setup_listening_socket()
{
    struct sockaddr_in server_addr, player_addr;
    socklen_t addr_len = sizeof(player_addr);
    // create listening socket
    listening_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listening_fd == -1)
    {
        perror("Server socket creation failed");
        exit(EXIT_FAILURE);
    }
    // set port reused
    int optval = 1;
    if (setsockopt(listening_fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0)
    {
        std::cerr << "Failed to set SO_REUSEADDR!" << std::endl;
        close(listening_fd);
        exit(EXIT_FAILURE);
    }
    // bind port
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(this->server_port); // host order to network order
    if (::bind(listening_fd, (struct sockaddr *)(&server_addr), sizeof(server_addr)) < 0)
    {
        perror("Server socket bind port failuer");
        close(listening_fd);
        exit(EXIT_FAILURE);
    }
    // start listening for connection
    if (listen(listening_fd, MAX_CLIENT) < 0)
    {
        // if listen failed
        perror("Listen failed");
        close(listening_fd);
        exit(EXIT_FAILURE);
    }
}
proxy::proxy(int listening_port) : server_port(listening_port)
{
    // set status of socket as listening
    setup_listening_socket();
    // wait for client connection
    accept_connection();
}

/**
 *  wait for client connection
 */
void proxy::accept_connection()
{
    sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    while (true)
    {
        int client_fd = accept(listening_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0)
        {
            perror("Player connect failed");
            close(client_fd);
            exit(EXIT_FAILURE);
        }
        // create a thread to handle request
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        uint16_t client_port = ntohs(client_addr.sin_port);
        client_connection_info request_client(client_ip, client_fd, client_port, request_uid);
        request_uid++; // update request uid
        std::thread handle_request_thread([this, request_client]()
                                          { this->handle_request(request_client); });
        handle_request_thread.detach();
        // handle_request(request_client);
    }
}
int proxy::handle_request(const client_connection_info &connection_info)
{
    // cout << "handle request start" << endl;
    // cout << "client ip : " << connection_info.get_client_host() << endl;
    // cout << "client port : " << connection_info.get_client_side_port() << endl;
    // cout << "request uid : " << connection_info.get_request_id() << endl;
    vector<char> request_buffer(BUFFER_SIZE, 0);
    int status = recv(connection_info.get_to_client_fd(), request_buffer.data(), BUFFER_SIZE, 0);
    if (status < 0)
    {
        // receive error
        std::cerr << "Error: proxy receive failed";
        return -1;
    }
    // connection is closed
    else if (status == 0)
    {
        std::cerr << "Client disconnected (fd: " << connection_info.get_to_client_fd() << ")"
                  << std::endl;
        return -2;
    }
    // receive correctly
    // parse http request string to boost::http_request
    http::request<http::string_body> req = parse_http_req(string(request_buffer.begin(),request_buffer.end()));
    std::cout << "Method: " << req.method_string() << "\n";              // GET
    std::cout << "Target: " << req.target() << "\n";                     // /index.html
    std::cout << "Version: " << req.version() << "\n";                   // 11 (表示 HTTP/1.1)
    std::cout << "Host: " << req[http::field::host] << "\n";             // www.example.com
    std::cout << "User-Agent: " << req[http::field::user_agent] << "\n"; // Mozilla/5.0
    std::cout << "Connection: " << req[http::field::connection] << "\n"; // keep-alive
    return 0;
}

client_connection_info::client_connection_info(string client_host, int whichfd, int client_port, int request_id) : client_host(client_host), to_client_fd(whichfd), client_side_port(client_port), request_id(request_id)
{
}

int main()
{
    proxy p(12345);
    return 0;
}