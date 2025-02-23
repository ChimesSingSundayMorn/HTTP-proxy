#include "proxy.h"
#include <thread>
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
   
    string response_str;
    int status = recv_http_response(connection_info.get_to_client_fd(),response_str);
    // receive correctly
    // parse http request string to boost::http_request
    http::request<http::string_body> req = parse_http_req(response_str);
    // std::cout << "Method: " << req.method_string() << "\n";              // GET
    // std::cout << "Target: " << req.target() << "\n";                     // /index.html
    // std::cout << "Version: " << req.version() << "\n";                   // 11 (表示 HTTP/1.1)
    // std::cout << "Host: " << req[http::field::host] << "\n";             // www.example.com
    // std::cout << "User-Agent: " << req[http::field::user_agent] << "\n"; // Mozilla/5.0
    // std::cout << "Connection: " << req[http::field::connection] << "\n"; // keep-alive
    if(req.method_string() == "GET"){
        handle_get(req,connection_info);
    }
    else if(req.method_string() == "POST"){
        handle_post(req,connection_info);
    }
    else if(req.method_string() == "CONNECT"){
        handle_connect(req,connection_info);
    }
    return status;
}
//return a server fd to server
int proxy::connect_and_send_request(const http::request<http::string_body> &req, bool if_https){
    std::string host = req[boost::beast::http::field::host];
    std::string port = if_https ? "443" : "80"; // default port 80 for http request, 443 for https connect method
    size_t colon_pos = host.find(':');
    if (colon_pos != std::string::npos)
    {
        port = host.substr(colon_pos + 1); // analyze target port
        host = host.substr(0, colon_pos);  // analyze target ip
    }
    int to_real_server_fd = connect_to_server(host,atoi(port.c_str()));
    send_http_request(to_real_server_fd,req);
    return to_real_server_fd;


}
void proxy::handle_get(const http::request<http::string_body> &req,const client_connection_info &client_info)
{
    // parse request and get field we need
    // find from cache
    // if exist, return to user
    // if exist but expired, do something

    // if not exist, request from server
    int to_real_server_fd = connect_and_send_request(req, false);

    // get the response
    string response_str;
   
    //status is the length of http response
    int status = recv_http_response(to_real_server_fd,response_str);
    // cout << "response length " << response_str.length() << endl;
    // cout << response_str << endl;
    close(to_real_server_fd);
    // store it in cache(haven't finished)

    // send response back to client
    send_http_response(client_info.get_to_client_fd(),response_str);
    close(client_info.get_to_client_fd());
    

}
void proxy::handle_post(const http::request<http::string_body> &req,const client_connection_info &client_info)
{
   
    // request from server
    int to_real_server_fd = connect_and_send_request(req, false);

    // get the response
    string response_str;
   
    //status is the length of http response
    int status = recv_http_response(to_real_server_fd,response_str);
    // cout << "response length " << response_str.length() << endl;
    // cout << response_str << endl;
    close(to_real_server_fd);
  
    // send response back to client
    send_http_response(client_info.get_to_client_fd(),response_str);
    close(client_info.get_to_client_fd());
}


void proxy::handle_connect(const http::request<http::string_body> &req,const client_connection_info &client_info){
    // request from server
    int to_real_server_fd = connect_and_send_request(req, true);
    // send msg to client: 200 OK
    int to_client_fd = client_info.get_to_client_fd();
    string ok_msg = "HTTP/1.1 200 Connection Established\r\n\r\n";
    send(to_client_fd, ok_msg.data(), ok_msg.length(), 0);
    // get the response
    string response_str;
    // select()
    fd_set readfds;
    int n = max(to_client_fd, to_real_server_fd) + 1;
    // FD_ZERO(&readfds);
    FD_SET(to_client_fd, &readfds);
    FD_SET(to_real_server_fd, &readfds);
    while (true) {
        FD_ZERO(&readfds);
        int status = select(n, &readfds, NULL, NULL, NULL);

        if (status == -1) {
            cerr << "select failure." << endl;
            break;
        } else if (status == 0) {
            cout << "timeout!" << endl;
            break;
        } else {
            if (FD_ISSET(to_client_fd, &readfds)) {
                string request_str;
                int len = recv_http_request(to_client_fd, request_str);
                // forward the http request to server
                if(len > 0){ //receive correctly
                    send_http_request(to_real_server_fd, request_str);
                }
                else if(len == 0){
                    //connection to client close, should close to server fd
                    shutdown(to_real_server_fd,SHUT_WR);
                    close(to_real_server_fd);
                    break;
                }
                else{
                    //receive error
                    break;
                }
               
            }
            if (FD_ISSET(to_real_server_fd, &readfds)) {
                string response_str;
                int len = recv_http_response(to_real_server_fd, response_str);
                // forward the http request to server
                if(len > 0){
                    send_http_response(to_client_fd, response_str);
                }
                else if(len == 0){
                    close(to_client_fd);
                    break;
                }
                else{
                    //receive error
                    break;
                }
                
            }
        }
    }
    close(to_real_server_fd);
    close(to_client_fd);
}


client_connection_info::client_connection_info(string client_host, int whichfd, int client_port, int request_id) : client_host(client_host), to_client_fd(whichfd), client_side_port(client_port), request_id(request_id)
{
}

int main()
{
    proxy p(12345);
    return 0;
}