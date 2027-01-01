#pragma once
#include <functional>
#include <string>
namespace net {
struct Reply { int status = 0; std::string body; };    // status 0 = could not connect
void request(std::string method, std::string path, std::string body, std::function<void(Reply)> done);   // done runs on the main thread
void requestAs(const std::string& token, std::string method, std::string path, std::string body, std::function<void(Reply)> done);   // as the owner of this token instead of the one from setToken
void pump();                                           // call from the main thread
void configure(const std::string& baseUrl);
void setToken(const std::string& t);
bool configured();
}
std::string jsonStr(const std::string& s);                              // quoted and escaped
std::string jsonGet(const std::string& json, const std::string& key);   // flat lookup of a string/number/bool value
