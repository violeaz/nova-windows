#include "stdafx.h"
#include "NovaCloudPinyin.h"

#include <chrono>
#include <iterator>
#include <memory>
#include <sstream>
#include <string_view>
#include <boost/property_tree/json_parser.hpp>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace nova {
namespace {

using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

std::string ParseBaiduResponse(const std::string& body, std::string_view pinyin) {
  using boost::property_tree::ptree;
  std::istringstream stream(body);
  ptree json;
  boost::property_tree::read_json(stream, json);
  if (json.get<std::string>("status", "") != "T" ||
      json.get<std::string>("errno", "") != "0")
    return {};
  const auto groups = json.get_child_optional("result");
  if (!groups || groups->empty())
    return {};
  for (const auto& entry : groups->front().second) {
    const auto& candidate = entry.second;
    // Baidu also offers corrections with a different reading.
    if (candidate.size() >= 3 &&
        std::next(candidate.begin(), 2)->second.get<std::string>("pinyin", "") == pinyin)
      return candidate.front().second.get_value<std::string>();
  }
  return {};
}

CloudPinyin::Reply FetchUrl(const wchar_t* host, const std::wstring& path, const std::string& payload = {}) {
  HttpHandle session(WinHttpOpen(L"Nova Cloud Pinyin/1.0",
                                  WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0),
                     WinHttpCloseHandle);
  if (!session || !WinHttpSetTimeouts(session.get(), 1500, 1500, 1500, 1500))
    return {{}, true};
  HttpHandle connection(WinHttpConnect(session.get(), host,
                                         INTERNET_DEFAULT_HTTPS_PORT, 0),
                        WinHttpCloseHandle);
  if (!connection)
    return {{}, true};
  HttpHandle request(WinHttpOpenRequest(connection.get(), payload.empty() ? L"GET" : L"POST", path.c_str(),
                                        nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE),
                     WinHttpCloseHandle);
  DWORD disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS |
                   WINHTTP_DISABLE_AUTHENTICATION;
  if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE,
                                    &disabled, sizeof(disabled)) ||
      !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                          payload.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(payload.data()),
                          static_cast<DWORD>(payload.size()), static_cast<DWORD>(payload.size()), 0) ||
      !WinHttpReceiveResponse(request.get(), nullptr))
    return {{}, true};

  DWORD status = 0;
  DWORD size = sizeof(status);
  if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE |
                                             WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                           WINHTTP_NO_HEADER_INDEX) || status != 200)
    return {{}, true};
  std::string body;
  char chunk[4096];
  DWORD read = 0;
  do {
    if (!WinHttpReadData(request.get(), chunk, sizeof(chunk), &read) ||
        body.size() + read > 32 * 1024)
      return {{}, true};
    body.append(chunk, read);
  } while (read != 0);
  return {std::move(body), false};
}

// The first UTF-16LE candidate follows the 20-byte header and a 16-bit
// byte length. Bounds and UTF-16 validity are checked before conversion.
std::string ParseSogouResponse(std::string_view body) {
  if(body.size()<22) return {};
  const auto u16=[&](size_t at) {return static_cast<unsigned char>(body[at]) |
      (static_cast<unsigned char>(body[at+1])<<8);};
  const auto count=u16(18),size=u16(20);
  if(count<1 || count>32 || size==0 || size>96 || size%2 || size>body.size()-22) return {};
  std::wstring wide;
  for(size_t at=22;at<22+size;at+=2) wide.push_back(static_cast<wchar_t>(u16(at)));
  const int length=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide.data(),static_cast<int>(wide.size()),nullptr,0,nullptr,nullptr);
  if(length<=0) return {};
  std::string text(length,'\0');
  WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide.data(),static_cast<int>(wide.size()),text.data(),length,nullptr,nullptr);
  return text;
}

CloudPinyin::Reply FetchPinyin(std::string_view pinyin, CloudEngine engine) {
  if (pinyin.empty() || pinyin.size()>192) return {};
  std::wstring escaped;
  for (char ch:pinyin) {
    if(ch=='\'') escaped+=L"%27";
    else if(ch>='a' && ch<='z') escaped+=static_cast<wchar_t>(ch);
    else return {};
  }
  CloudPinyin::Reply response;
  if(engine==CloudEngine::Sogou) {
    // Wire layout documented by the librime-cloud / rime-wenyun projects:
    // byte length, 7-byte token, byte input length, ASCII pinyin, XOR checksum.
    std::string payload(1,static_cast<char>(pinyin.size()+10));
    payload.append("\0\5\0\0\0\0\1",7);
    payload.push_back(static_cast<char>(pinyin.size()));
    payload.append(pinyin);
    unsigned char checksum=0;
    for(unsigned char ch:payload) checksum^=ch;
    payload.push_back(static_cast<char>(checksum));
    response=FetchUrl(L"shouji.sogou.com",
        L"/web_ime/mobile.php?durtot=0&h=000000000000000&r=store_mf_wandoujia&v=3.7",payload);
  } else if (engine == CloudEngine::Bing) {
    // Bing search suggestions, not an IME API. Request the Chinese market and
    // accept only complete Han suggestions of the requested syllable count.
    std::wstring joined;
    for (char ch : pinyin) if (ch != '\'') joined += static_cast<wchar_t>(ch);
    response=FetchUrl(L"api.bing.com", L"/qsonhs.aspx?type=cb&market=zh-CN&mkt=zh-CN&q="+joined);
  } else response=FetchUrl(L"olimenew.baidu.com",
      L"/py?input="+escaped+L"&inputtype=py&resultcoding=utf-8");
  if(response.error) return response;
  try {
    std::string result;
    if(engine==CloudEngine::Sogou) {
      result=ParseSogouResponse(response.text);
    } else if (engine == CloudEngine::Bing) {
      boost::property_tree::ptree json;
      std::istringstream stream(response.text);
      boost::property_tree::read_json(stream, json);
      std::string joined;
      size_t syllables = 1;
      for (char ch : pinyin) { if (ch == '\'') ++syllables; else joined += ch; }
      if (json.get<std::string>("AS.Query", "") != joined) return {};
      const auto rows = json.get_child_optional("AS.Results");
      if (rows) for (const auto& row : *rows) {
        const auto suggestions = row.second.get_child_optional("Suggests");
        if (!suggestions) continue;
        for (const auto& entry : *suggestions) {
          const auto text = entry.second.get<std::string>("Txt", "");
          const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
              text.data(), static_cast<int>(text.size()), nullptr, 0);
          if (size != syllables) continue;
          std::wstring wide(size, L'\0');
          MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), size);
          if (std::all_of(wide.begin(), wide.end(), [](wchar_t c) {return c >= 0x3400 && c <= 0x9fff;})) {
            result = text; break;
          }
        }
        if (!result.empty()) break;
      }
    } else result=ParseBaiduResponse(response.text,pinyin);
    if(result.size()<=96 && result.find('\0')==std::string::npos) return {std::move(result),false};
  } catch(const boost::property_tree::ptree_error&) {}
  return {{},true};
}

// Search suggestions validate an exact Latin token; suffixes (downloads,
// official sites, etc.) are evidence only and are never committed. This path
// uses the selected provider, independent of its Chinese IME endpoint.
CloudPinyin::Reply FetchEnglish(std::string_view raw, CloudEngine engine) {
  if(raw.size()<4 || raw.size()>24 || !std::all_of(raw.begin(),raw.end(),[](char c){return c>='a'&&c<='z';})) return {};
  const std::wstring key(raw.begin(),raw.end());
  CloudPinyin::Reply response;
  if(engine==CloudEngine::Bing)
    response=FetchUrl(L"api.bing.com",L"/qsonhs.aspx?type=cb&market=zh-CN&mkt=zh-CN&q="+key);
  else if(engine==CloudEngine::Sogou)
    response=FetchUrl(L"sor.html5.qq.com",L"/api/getsug?key="+key);
  else response=FetchUrl(L"suggestion.baidu.com",L"/su?wd="+key+L"&cb=nova&ie=utf-8");
  if(response.error || response.text.empty()) return response;
  // Sogou's mobile suggestion JSONP is GBK; parse only after converting it.
  if(engine==CloudEngine::Sogou && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,response.text.data(),static_cast<int>(response.text.size()),nullptr,0)) {
    const int size=MultiByteToWideChar(936,0,response.text.data(),static_cast<int>(response.text.size()),nullptr,0);
    if(size<=0) return {{},true};
    std::wstring wide(size,L'\0');MultiByteToWideChar(936,0,response.text.data(),static_cast<int>(response.text.size()),wide.data(),size);
    const int bytes=WideCharToMultiByte(CP_UTF8,0,wide.data(),size,nullptr,0,nullptr,nullptr);
    std::string utf8(bytes,'\0');WideCharToMultiByte(CP_UTF8,0,wide.data(),size,utf8.data(),bytes,nullptr,nullptr);
    response.text=std::move(utf8);
  }
  try {
    using boost::property_tree::ptree;
    ptree json;std::vector<std::string> suggestions;
    if(engine==CloudEngine::Bing) {
      std::istringstream stream(response.text);boost::property_tree::read_json(stream,json);
      if(json.get<std::string>("AS.Query","")!=raw) return {};
      if(auto rows=json.get_child_optional("AS.Results")) for(const auto& row:*rows)
        if(auto list=row.second.get_child_optional("Suggests")) for(const auto& item:*list)
          suggestions.push_back(item.second.get<std::string>("Txt",""));
    } else {
      const auto begin=engine==CloudEngine::Sogou ? response.text.find('[') : response.text.find("s:[");
      const auto end=response.text.rfind(']');
      if(begin==std::string::npos || end==std::string::npos || end<=begin) return {{},true};
      const auto offset=begin+(engine==CloudEngine::Baidu ? 2:0);
      std::istringstream stream(response.text.substr(offset,end-offset+1));
      boost::property_tree::read_json(stream,json);
      if(engine==CloudEngine::Sogou) {
        if(json.size()<2 || json.front().second.get_value<std::string>()!=raw) return {};
        for(const auto& item:std::next(json.begin())->second) suggestions.push_back(item.second.get_value<std::string>());
      } else for(const auto& item:json) suggestions.push_back(item.second.get_value<std::string>());
    }
    std::vector<std::string> evidence;std::string spelling;
    for(const auto& text:suggestions) {
      size_t n=0;while(n<text.size() && ((text[n]>='a'&&text[n]<='z')||(text[n]>='A'&&text[n]<='Z'))) ++n;
      auto token=text.substr(0,n),lower=token;
      for(char& ch:lower) if(ch>='A'&&ch<='Z') ch+=32;
      if(lower!=raw || (n<text.size() && text[n]>='0'&&text[n]<='9')) continue;
      if(std::find(evidence.begin(),evidence.end(),text)!=evidence.end()) continue;
      evidence.push_back(text);
      if(spelling.empty() || token!=lower) spelling=token;
      if(n==text.size() || evidence.size()>=2) return {"~"+spelling,false};
    }
    return {};
  } catch(const boost::property_tree::ptree_error&) {return {{},true};}
}

}  // namespace

CloudPinyin::CloudPinyin(Fetch fetch, Clock clock)
    : fetch_(std::move(fetch)),
      clock_(clock ? std::move(clock) : [] { return GetTickCount64(); }) {}

std::string CloudPinyin::Poll(const std::string& spelling, CloudEngine engine) {
  const std::string provider=std::to_string(static_cast<int>(engine))+"@";
  const std::string query=spelling.empty() ? "" : provider+spelling;
  using namespace std::chrono_literals;
  const auto now = clock_();
  if (query != pending_) { pending_ = query; changed_at_ = now; }
  for (auto it = active_.begin(); it != active_.end();) {
    if (it->result.wait_for(0ms) != std::future_status::ready) { ++it; continue; }
    Reply reply;
    try { reply = it->result.get(); } catch (...) { reply.error = true; }
    if (query.empty()) status_ = !reply.text.empty() ? 2 : reply.error ? 4 : 3;
    const auto lifetime = reply.text.empty() ? 1500 : 10 * 60 * 1000;
    if (cache_.size() >= 256) {
      auto oldest = cache_.begin();
      for (auto entry = cache_.begin(); entry != cache_.end(); ++entry)
        if (entry->second.used < oldest->second.used) oldest = entry;
      cache_.erase(oldest);
    }
    cache_[it->query] = {std::move(reply), now + lifetime, now};
    it = active_.erase(it);
  }
  if (query.empty()) return {};  // Retain last-query status for the settings page.
  const auto delimiter = spelling.find('|');
  if (delimiter == std::string::npos) { status_=3; return {}; }
  std::string_view spans(spelling.data()+delimiter+1, spelling.size()-delimiter-1);
  std::string result;
  bool waiting=false, error=false;
  for (int i=0;i<7 && !spans.empty();++i) {
    const auto next=spans.find(';');
    const auto span=spans.substr(0,next);
    const auto split=span.rfind(':');
    if (split!=std::string_view::npos && split+1<span.size()) {
      const std::string word(span.substr(split+1)), key=provider+word;
      auto cached=cache_.find(key);
      if (cached!=cache_.end() && now>=cached->second.expires) {
        cache_.erase(cached); cached=cache_.end();
      }
      if (cached!=cache_.end()) {
        cached->second.used=now;
        error=error || cached->second.reply.error;
        if (!cached->second.reply.text.empty()) {
          result.append(span.substr(0,split+1));
          result.append(cached->second.reply.text); result.push_back('\n');
        }
      } else {
        waiting=true;
        const bool latin=word.front()=='~';
        bool running=false;
        size_t latin_count=0;
        for (const auto& job:active_) {
          running=running || job.query==key;
          if (job.latin) ++latin_count;
        }
        // Publish each completed span immediately. One Latin worker cannot
        // hold up Chinese results; the other two slots remain available to
        // the current input while an obsolete request is finishing.
        if (!running && active_.size()<3 && (!latin || latin_count==0) && now-changed_at_>=150) {
          try {
            auto job=std::async(std::launch::async,[fetch=fetch_,word,engine,latin] {
              return fetch ? fetch(word) : latin ? FetchEnglish(std::string_view(word).substr(1),engine) : FetchPinyin(word,engine);
            });
            active_.push_back({key,latin,std::move(job)}); ++requests_;
          } catch (const std::system_error&) {
            cache_[key]={{"",true},now+1500,now}; error=true;
          }
        }
      }
    }
    if (next==std::string_view::npos) break;
    spans.remove_prefix(next+1);
  }
  status_=!result.empty() ? 2 : waiting ? 1 : error ? 4 : 3;
  return result;
}

}  // namespace nova
