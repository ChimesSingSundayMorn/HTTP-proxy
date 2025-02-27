#include "proxy.h"
#include <thread>
#include "httpRequest.h"
#define BUFFER_SIZE 10e5
#define CACHE_SIZE 10
#define MULTI_THREAD 1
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
proxy::proxy(int listening_port, size_t cache_capacity,const string &log_path) : server_port(listening_port), cache(cache_capacity)
,logger(log_path)
{
    //set logger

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
            perror("client connect failed");
            close(client_fd);
            exit(EXIT_FAILURE);
        }
        //parse the ip and port
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        uint16_t client_port = ntohs(client_addr.sin_port);
        client_connection_info request_client(client_ip, client_fd, client_port, request_uid);
        request_uid++; // update request uid
        if (MULTI_THREAD)
        {
            try{
                std::thread handle_request_thread([this, request_client]()
                                              { this->handle_request(request_client); });
            handle_request_thread.detach();
            }
             // create a thread to handle request
            catch(runtime_error &e){
                cerr << e.what() << endl;
            }
        }
        else
        {
            handle_request(request_client);
        }
    }
}
int proxy::handle_request(const client_connection_info &connection_info)
{
    vector<char> request_buffer(BUFFER_SIZE, 0);
    int status = recv(connection_info.get_to_client_fd(), request_buffer.data(), BUFFER_SIZE, 0);
    string request_str(request_buffer.begin(), request_buffer.end());

    // string request_str;
    // int status = recv_http_request(connection_info.get_to_client_fd(),request_str);
    //  receive correctly
    //  parse http request string to boost::http_request
    http::request<http::string_body> req;
    try
    { 
        req = parse_http_req(request_str);
    }
    catch (runtime_error &e)
    {
        cout << e.what() << endl;
        return -1;
    }
    // std::cout << "Method: " << req.method_string() << "\n";              // GET
    // std::cout << "Target: " << req.target() << "\n";                     // /index.html
    // std::cout << "Version: " << req.version() << "\n";                   // 11 (表示 HTTP/1.1)
    // std::cout << "Host: " << req[http::field::host] << "\n";             // www.example.com
    // std::cout << "User-Agent: " << req[http::field::user_agent] << "\n"; // Mozilla/5.0
    // std::cout << "Connection: " << req[http::field::connection] << "\n"; // keep-alive
    if (req.method_string() == "GET")
    {
        handle_get(req, connection_info);
    }
    else if (req.method_string() == "POST")
    {
        handle_post(req, connection_info);
    }
    else if (req.method_string() == "CONNECT")
    {
        handle_connect(req, connection_info);
    }
    return status;
}
// return a server fd to server
int proxy::connect_to_send_request(const http::request<http::string_body> &req, bool if_https)
{
    std::string host = req[boost::beast::http::field::host]; // this field have had port
    std::string port = if_https ? "443" : "80";              // default port 80 for http request, 443 for https connect method
    size_t colon_pos = host.find(':');
    if (colon_pos != std::string::npos)
    {
        port = host.substr(colon_pos + 1); // analyze target port
        host = host.substr(0, colon_pos);  // analyze target ip
    }
    int to_real_server_fd = connect_to_server(host, atoi(port.c_str()));
    // send_http_request(to_real_server_fd,req);
    return to_real_server_fd;
}
void proxy::handle_get(http::request<http::string_body> &req, const client_connection_info &client_info)
{
    // parse request and get url
    string url;

    try
    {
        url = getFullUrl(req);
    }
    catch (runtime_error &e)
    {
        // log the error
        return;
    }
    modify_request(req); // modify connection strategy of request to close
    // cout << url << endl;
    // to be done: client can send request that "I don't want get it from cache",
    // we need to parse the request and find it
    // find from cache
    shared_ptr<http::response<http::string_body>> response_ptr = nullptr;
    bool needRevalidation = client_need_revalidation(req); // find if client's request says we need revalidation
    int cache_status = cache.try_get_data(url, needRevalidation, response_ptr);//try to get it from cache, with 
    //different strategy
    // if exist and not expired and don't need revalidation, send back to client
    if (cache_status == CAN_RETURN_DIRECTLY)
    {
        logger.log(to_string(request_uid) + ": in cache, valid");
        send_http_response(client_info.get_to_client_fd(), *(response_ptr.get()));
        return;
    }
    int to_real_server_fd = connect_to_send_request(req, false);
    if (cache_status == NOT_EXIST)
    {
        // cache entry doesn't exist, fetch it from server
        logger.log(to_string(request_uid) + ": not in cache");
        int send_status = send_http_request(to_real_server_fd, req);
        if (send_status != 0)
        {
            cerr << "send request to server error" << endl;
            return;
        }
        // get response from server
        string response_str;
        int recv_status = recv_http_response(to_real_server_fd, response_str);
        if (recv_status < 0)
        {
            cerr << "receive response from server error in get" << endl;
            return;
        }
        // add it to my cache
        http::response<http::string_body> myresponse = parse_http_response(response_str);
        cache.put(url, make_shared<http::response<http::string_body>>(myresponse));
        //send back to client
        send_http_response(client_info.get_to_client_fd(), response_str);
    }
    else if (cache_status == NEED_REVALIDATION)
    {
        cout << "revalidation phase" << endl;
        //compose revalidate request 
        auto revalidate_request = compose_revalidate_request(*(response_ptr.get()),req);
        //danger: what if response in cache doesn't have enough information?(no etag or no last-modified)
        
        //send revalidate request to server
        send_http_request(to_real_server_fd,revalidate_request);
        //get response from server, if it's 304, return the response in cache
        //(multi-thread danger:what if we don't have it now in our cache?)
        auto revalidate_response = recv_revalidate_response(to_real_server_fd);
        //if it's 200 and we don't have private cache-control in our request, update cache
        auto response_status = revalidate_response.result();
        // cout << response_status << endl;
        if(response_status == http::status::ok){
            cache.put(url,make_shared<http::response<http::string_body>>(revalidate_response));
            send_http_response(client_info.get_to_client_fd(),revalidate_response);
            return;
        }
        else if(response_status == http::status::not_modified){
            
            send_http_response(client_info.get_to_client_fd(),*(response_ptr.get()));
            //need to modify expire date in cache
            cache.put(url,make_shared<http::response<http::string_body>>(revalidate_response)); //also need to update cache
            //because we need to update modified-since and maxage
            return;
        }
        //send back to client
        else{
            //error status
            throw runtime_error("Revalidation got invalid status");
            return;
        }

    }
}
void proxy::handle_post(http::request<http::string_body> &req, const client_connection_info &client_info)
{

    // request from server
    int to_real_server_fd = connect_to_send_request(req, false);
    modify_request(req);
    send_http_request(to_real_server_fd, req);
    // get the response
    string response_str;

    // status is the length of http response
    int status = recv_http_response(to_real_server_fd, response_str);
    // cout << "response length " << response_str.length() << endl;
    // cout << response_str << endl;
    // close(to_real_server_fd);

    // send response back to client
    send_http_response(client_info.get_to_client_fd(), response_str);
    // close(client_info.get_to_client_fd());
}

void proxy::handle_connect(http::request<http::string_body> &req, const client_connection_info &client_info)
{
    // request from server
    int to_real_server_fd = connect_to_send_request(req, true);
    // send msg to client: 200 OK
    int to_client_real_fd = client_info.get_to_client_fd();
    string ok_msg = "HTTP/1.1 200 Connection Established\r\n\r\n";
    send(to_client_real_fd, ok_msg.data(), ok_msg.length(), 0);
    fd_set fds;
    int client_fd = client_info.get_to_client_fd();
    int nfds = max(client_fd, to_real_server_fd);

    bool flag = true;
    while (flag)
    {
        FD_ZERO(&fds);
        FD_SET(to_real_server_fd, &fds);
        FD_SET(client_fd, &fds);
        select(nfds + 1, &fds, NULL, NULL, NULL);
        vector<int> read_fd_set{client_fd, to_real_server_fd};

        for (int i = 0; i < 2; i++)
        {
            if (FD_ISSET(read_fd_set[i], &fds))
            {

                forward_data_once(read_fd_set[i], read_fd_set[1 - i]);
            }
        }
    }
}
http::request<http::string_body> proxy::compose_revalidate_request(const http::response<http::string_body> &old_response,
    const http::request<http::string_body> &old_request){
    //parse old response, get the etag and last-modified
    auto etag_it = old_response.find(http::field::etag);
    auto last_modified_it = old_response.find(http::field::last_modified);
    http::request<http::string_body> revalidate_request = old_request;
    if(etag_it != old_response.end()){
        //append etag to if-non-match field of request
        revalidate_request.set(http::field::if_none_match, etag_it->value());
    }
    if(last_modified_it != old_response.end()){
        //append if-modified-since
       revalidate_request.set(http::field::if_modified_since, last_modified_it->value());
    }
    return revalidate_request;

}
http::response<http::string_body> proxy::recv_revalidate_response(int which_fd){
    string response_str;
    int recv_status = recv_http_response(which_fd,response_str);
    if(recv_status <= 0){
        throw runtime_error("receive revalidate response from server failed");
    }
    return parse_http_response(response_str);
}
client_connection_info::client_connection_info(string client_host, int whichfd, int client_port, int request_id) : client_host(client_host), to_client_fd(whichfd), client_side_port(client_port), request_id(request_id)
{
}

int main()
{
    proxy p(12345, CACHE_SIZE,"./log.txt");
    return 0;
}