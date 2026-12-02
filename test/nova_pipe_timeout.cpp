#include <windows.h>
#include <PipeChannel.h>
#include <cassert>
#include <thread>
#include <vector>
#include <cstdio>
int main() {
  for (bool stall : {false,true}) {
    std::wstring name=L"\\\\.\\pipe\\NovaTimeoutTest"+std::to_wstring(GetCurrentProcessId());
    HANDLE server=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX,PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT,1,65536,65536,0,nullptr);
    assert(server!=INVALID_HANDLE_VALUE);
    std::thread worker([&] {
      if (!ConnectNamedPipe(server,nullptr)) assert(GetLastError()==ERROR_PIPE_CONNECTED);
      DWORD key=0,n=0;assert(ReadFile(server,&key,4,&n,nullptr)&&n==4&&key==7);
      if(stall) Sleep(800);
      else {
        struct {DWORD result;wchar_t text[4];} response{42,L"ok"};
        assert(WriteFile(server,&response,sizeof(response),&n,nullptr));
        FlushFileBuffers(server);
      }
      DisconnectNamedPipe(server);CloseHandle(server);
    });
    weasel::PipeChannel<DWORD> channel(std::move(name));
    DWORD request=7; ULONGLONG start=GetTickCount64();
    try {
      auto result=channel.Transact(request);assert(!stall&&result==42);
      channel.HandleResponseData([](LPWSTR text,UINT){assert(wcscmp(text,L"ok")==0);return true;});
      channel.Disconnect();
    }catch(DWORD error){printf("pipe error %lu (stall=%d)\n",error,stall);fflush(stdout);assert(stall&&error==ERROR_TIMEOUT);assert(!channel.Connected());}
    auto elapsed=GetTickCount64()-start;assert(elapsed<1500);
    printf("%s completed in %llu ms\n",stall?"unresponsive server":"normal response",elapsed);
    worker.join();
  }
}
