#include <windows.h>
#include "../RimeWithWeasel/NovaCloudPinyin.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

int main(int argc, char**) {
  setvbuf(stdout,nullptr,_IONBF,0);
  if (argc > 1) {
    nova::CloudPinyin cloud;
    std::string result;
    for (int i=0;i<160 && result.empty() && cloud.status()!=4;++i) {
      result=cloud.Poll("ykvirflk|0:8:0:8:ying'zhi'ren'ling");
      Sleep(50);
    }
    printf("Baidu status=%u requests=%u bytes=%zu\n",cloud.status(),cloud.requests(),result.size());
    assert(cloud.status()==2 && result.find(u8"影之刃零")!=std::string::npos);
    result.clear();
    for(int i=0;i<160 && result.empty();++i) {
      result=cloud.Poll("nihk|0:4:0:4:ni'hao",nova::CloudEngine::Sogou);
      Sleep(50);
    }
    printf("Sogou status=%u requests=%u bytes=%zu\n",cloud.status(),cloud.requests(),result.size());
    assert(cloud.status()==2 && result.find(u8"你好")!=std::string::npos);
    result.clear();
    for(int i=0;i<160 && result.empty();++i) {
      result=cloud.Poll("meme|0:14:0:14:ha'ji'mi'nan'bei'lv'dou",nova::CloudEngine::Sogou);
      Sleep(50);
    }
    assert(result.find(u8"哈基米南北绿豆")!=std::string::npos);
    puts("PASS Sogou full-phrase meme response");
    for (const auto* query : {"nihk|0:4:0:4:ni'hao", "meme|0:14:0:14:ha'ji'mi'nan'bei'lv'dou"}) {
      result.clear();
      for (int i=0;i<160 && result.empty();++i) {
        result=cloud.Poll(query,nova::CloudEngine::Bing);
        Sleep(50);
      }
      printf("Bing status=%u requests=%u bytes=%zu\n",cloud.status(),cloud.requests(),result.size());
      assert(cloud.status()==2 && !result.empty());
      if (std::string(query).find("meme") == 0) assert(result.find(u8"哈基米南北绿豆")!=std::string::npos);
      else assert(result.find(u8"你好")!=std::string::npos);
    }
    for(auto engine : {nova::CloudEngine::Baidu,nova::CloudEngine::Sogou,nova::CloudEngine::Bing}) {
      result.clear();
      for(int i=0;i<200 && result.empty();++i) {
        result=cloud.Poll("warudo|0:6:0:6:~warudo",engine);Sleep(50);
      }
      printf("Latin engine=%d status=%u response=%s\n",int(engine),cloud.status(),result.c_str());
      assert(result.find("0:6:0:6:~")!=std::string::npos);
      assert(result.find("download")==std::string::npos);
    }
    puts("PASS Bing Chinese search suggestions with full syllable coverage");
    return 0;
  }
  uint64_t now=0;
  std::promise<void> gate;
  auto ready=gate.get_future().share();
  nova::CloudPinyin cloud([&](std::string_view text) -> nova::CloudPinyin::Reply {
    if(text=="slow") ready.wait();
    if(text=="empty") return {};
    if(text=="failure") return {{},true};
    return {std::string(text),false};
  },[&]{return now;});
  const auto poll=[&](const char* query,unsigned state) {
    for(int i=0;i<100;++i) {auto s=cloud.Poll(query);if(cloud.status()==state) return s;Sleep(2);}
    assert(false);return std::string();
  };
  cloud.Poll("a|0:2:0:2:slow");now=149;cloud.Poll("a|0:2:0:2:slow");assert(cloud.requests()==0);
  now=150;cloud.Poll("a|0:2:0:2:slow");assert(cloud.requests()==1);
  cloud.Poll("b|0:2:0:2:latest");now+=150;cloud.Poll("b|0:2:0:2:latest");
  assert(poll("b|0:2:0:2:latest",2)=="0:2:0:2:latest\n");assert(cloud.requests()==2);
  gate.set_value();Sleep(5);
  assert(cloud.Poll("b|0:2:0:2:latest")=="0:2:0:2:latest\n"); // obsolete reply never replaces latest
  cloud.Poll("c|0:2:0:2:empty");now+=150;cloud.Poll("c|0:2:0:2:empty");poll("c|0:2:0:2:empty",3);
  cloud.Poll("d|0:2:0:2:failure");now+=150;cloud.Poll("d|0:2:0:2:failure");poll("d|0:2:0:2:failure",4);
  cloud.Poll("e|0:2:0:2:new");now+=150;cloud.Poll("e|0:2:0:2:new");assert(poll("e|0:2:0:2:new",2)=="0:2:0:2:new\n");
  auto count=cloud.requests();assert(cloud.Poll("b|0:2:0:2:latest")=="0:2:0:2:latest\n" && cloud.requests()==count);
  assert(cloud.Poll("b|0:2:0:2:latest",nova::CloudEngine::Sogou).empty());
  now+=150;cloud.Poll("b|0:2:0:2:latest",nova::CloudEngine::Sogou);
  assert(cloud.requests()==count+1); // same spelling, different provider/cache
  std::promise<void> latin_gate;
  auto latin_ready=latin_gate.get_future().share();
  nova::CloudPinyin streaming([&](std::string_view word)->nova::CloudPinyin::Reply {
    if(word.front()=='~') latin_ready.wait();
    return {std::string(word),false};
  },[&]{return now;});
  const std::string batch="raw|0:4:0:4:han;0:4:0:4:~latin";
  streaming.Poll(batch);now+=150;streaming.Poll(batch);
  std::string partial;
  for(int i=0;i<100 && partial.empty();++i) { partial=streaming.Poll(batch);Sleep(2); }
  assert(partial=="0:4:0:4:han\n"); // must not wait for Latin completion
  const auto requests=streaming.requests();
  const std::string focused="raw|0:4:0:4:han;2:6:2:6:~other";
  assert(streaming.Poll(focused)==partial && streaming.requests()==requests);
  assert(streaming.Poll("edited|4:8:4:8:han")=="4:8:4:8:han\n"); // same reading, new coordinates
  assert(streaming.Poll("").empty()); // cancelled/private never returns cached text
  latin_gate.set_value();
  for(int i=0;i<100;++i) { streaming.Poll("edited|4:8:4:8:han");Sleep(2); }
  assert(streaming.Poll("edited|4:8:4:8:han")=="4:8:4:8:han\n");
  puts("PASS incremental Chinese results, focus-independent cache, exact current coordinates and stale Latin isolation");
  printf("PASS debounce, latest-query concurrency, empty/error isolation and cache\n");
}
