#include "stdafx.h"

#include <PipeChannel.h>

using namespace weasel;
using namespace std;
using namespace boost;

#define _ThrowLastError throw ::GetLastError()
#define _ThrowCode(__c) throw __c
#define _ThrowIfNot(__c)                 \
  {                                      \
    DWORD err;                           \
    if ((err = ::GetLastError()) != __c) \
      throw err;                         \
  }

PipeChannelBase::PipeChannelBase(std::wstring&& pn_cmd,
                                 size_t bs = 4 * 1024,
                                 SECURITY_ATTRIBUTES* s = NULL)
    : pname(pn_cmd), buff_size(bs), sa(s) {};

PipeChannelBase::~PipeChannelBase() {
  // Thread-specific pointers are cleaned up automatically
}

bool PipeChannelBase::_Ensure() {
  try {
    HANDLE* phandle = _GetPipeHandle();
    if (_Invalid(*phandle)) {
      *phandle = _Connect(pname.c_str());
      return !_Invalid(*phandle);
    }
  } catch (...) {
    return false;
  }

  return true;
}

HANDLE PipeChannelBase::_Connect(const wchar_t* name) {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  pipe = _TryConnect();
  if (_Invalid(pipe)) {
    if (!::WaitNamedPipe(name, 200)) _ThrowLastError;
    pipe = _TryConnect();
    if (_Invalid(pipe)) throw static_cast<DWORD>(ERROR_PIPE_BUSY);
  }
  DWORD mode = PIPE_READMODE_MESSAGE;
  if (!SetNamedPipeHandleState(pipe, &mode, NULL, NULL)) {
    DWORD error = GetLastError();
    CloseHandle(pipe);
    throw error;
  }
  return pipe;
}

void PipeChannelBase::_Reconnect() {
  HANDLE* phandle = _GetPipeHandle();
  _FinalizePipe(*phandle);
  _Ensure();
}

HANDLE PipeChannelBase::_TryConnect() {
  auto pipe = ::CreateFile(pname.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
  if (!_Invalid(pipe)) {
    // connected to the pipe
    return pipe;
  }
  // being busy is not really an error since we just need to wait.
  _ThrowIfNot(ERROR_PIPE_BUSY);
  // All pipe instances are busy
  return INVALID_HANDLE_VALUE;
}

// Client I/O runs on an application's input thread. Never wait indefinitely
// for inference or a blocked server; server-side handles remain synchronous.
BOOL PipeChannelBase::_Io(HANDLE pipe, void* data, DWORD size,
                         DWORD* transferred, bool write) {
  if (pipe != *_GetPipeHandle())
    return write ? WriteFile(pipe, data, size, transferred, nullptr)
                 : ReadFile(pipe, data, size, transferred, nullptr);
  OVERLAPPED ov{};
  ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ov.hEvent) return FALSE;
  BOOL ok = write ? WriteFile(pipe, data, size, transferred, &ov)
                  : ReadFile(pipe, data, size, transferred, &ov);
  DWORD error = ok ? ERROR_SUCCESS : GetLastError();
  if (!ok && error == ERROR_IO_PENDING) {
    if (WaitForSingleObject(ov.hEvent, 500) == WAIT_OBJECT_0) {
      ok = GetOverlappedResult(pipe, &ov, transferred, FALSE);
      error = ok ? ERROR_SUCCESS : GetLastError();
    } else {
      CancelIoEx(pipe, &ov);
      GetOverlappedResult(pipe, &ov, transferred, TRUE);
      error = ERROR_TIMEOUT;
    }
  }
  CloseHandle(ov.hEvent);
  SetLastError(error);
  return ok;
}

size_t PipeChannelBase::_WritePipe(HANDLE pipe, size_t s, char* b) {
  DWORD written = 0;
  if (!_Io(pipe, b, static_cast<DWORD>(s), &written, true)) _ThrowLastError;
  if (written != s) throw static_cast<DWORD>(ERROR_WRITE_FAULT);
  // FlushFileBuffers waits for the peer to read, and can deadlock its UI thread.
  return written;
}

void PipeChannelBase::_FinalizePipe(HANDLE& p) {
  if (!_Invalid(p)) {
    DisconnectNamedPipe(p);
    CloseHandle(p);
  }
  p = INVALID_HANDLE_VALUE;
}

void PipeChannelBase::_Receive(HANDLE pipe, LPVOID msg, size_t rec_len) {
  DWORD lread;
  BOOL success = _Io(pipe, msg, static_cast<DWORD>(rec_len), &lread, false);
  if (success && lread != rec_len) throw static_cast<DWORD>(ERROR_INVALID_DATA);
  if (success) memset(_GetContext()->buffer.get(), 0, buff_size);
  if (!success) {
    _ThrowIfNot(ERROR_MORE_DATA);

    auto ctx = _GetContext();
    memset(ctx->buffer.get(), 0, buff_size);
    success = _Io(pipe, ctx->buffer.get(), static_cast<DWORD>(buff_size), &lread, false);
    if (!success) {
      _ThrowLastError;
    }
  }
  _GetContext()->has_body = false;
}

HANDLE PipeChannelBase::_ConnectServerPipe(std::wstring& pn) {
  HANDLE pipe =
      CreateNamedPipe(pn.c_str(), PIPE_ACCESS_DUPLEX,
                      PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                      PIPE_UNLIMITED_INSTANCES, buff_size, buff_size, 0, sa);
  if (pipe == INVALID_HANDLE_VALUE || !::ConnectNamedPipe(pipe, NULL)) {
    _ThrowLastError;
  }
  return pipe;
}
