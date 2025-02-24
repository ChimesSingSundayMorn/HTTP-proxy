#include "lruCache.h"
#include<string>
#include "netutil.h"
using namespace std;
namespace beast = boost::beast;
namespace http = beast::http;
namespace asio = boost::asio;
class proxyCache:public LRUCache<string,http::response<http::string_body>>
{
public:
    
};