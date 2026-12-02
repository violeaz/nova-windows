#pragma once

#include <future>
#include <functional>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nova {
enum class CloudEngine { Baidu, Sogou, Bing };

class CloudPinyin {
 public:
  struct Reply { std::string text; bool error = false; };
  // Fetch one spelling, prefixed with '~' for a literal Latin word.
  using Fetch = std::function<Reply(std::string_view)>;
  using Clock = std::function<uint64_t()>;
  explicit CloudPinyin(Fetch fetch = {}, Clock clock = {});
  // Called with the server's IME lock held. The worker owns only its query.
  std::string Poll(const std::string& query, CloudEngine engine = CloudEngine::Baidu);
  unsigned status() const { return status_; }
  unsigned requests() const { return requests_; }

 private:
  struct Request { std::string query; bool latin; std::future<Reply> result; };
  struct Cache { Reply reply; uint64_t expires; uint64_t used; };
  std::vector<Request> active_;
  Fetch fetch_;
  Clock clock_;
  std::string pending_;
  unsigned long long changed_at_ = 0;
  unsigned status_ = 0, requests_ = 0;
  std::unordered_map<std::string, Cache> cache_;
};

}  // namespace nova
