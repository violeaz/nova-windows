#include <WeaselUI.h>
#include "NovaCompatPanel.h"
#include <cassert>
#include <cstdio>
int main(){
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  weasel::UI ui;weasel::NovaCompatPanel panel(ui);
  ui.ctx().nova.on=true;ui.ctx().nova.has_tree=true;
  ui.ctx().nova.input=L"veheyiwzne";
  ui.ctx().nova.tree=L"0a0\t0\t2\tve\t这\x1f\n0qoa0\t2\t8\theyiwz\t何意味\x1f\n0a0\t8\t10\tne\t呢\x1f";
  ui.ctx().cinfo.candies.emplace_back(L"这何意味呢");
  ui.ctx().preedit.str=L"这何意味呢";ui.status().composing=true;
  assert(panel.Create(nullptr));panel.MoveTo(RECT{100,100,101,120});
  panel.ShowWindow(SW_SHOWNOACTIVATE);
  RECT r{};assert(GetWindowRect(panel.hwnd(),&r));
  assert(IsWindowVisible(panel.hwnd())&&r.right-r.left>50&&r.bottom-r.top>20);
  assert(GetWindowLongPtrW(panel.hwnd(),GWL_EXSTYLE)&WS_EX_LAYERED);
  printf("software layered candidate: %ld x %ld\n",r.right-r.left,r.bottom-r.top);
  int selections=0; ui.novaCallback()=[&](int kind,int){if(kind==weasel::NOVA_ACT_SELECT) ++selections;};
  ui.ctx().nova.has_tree=false; ui.ctx().nova.has_list=true;ui.ctx().nova.list=L"1";
  panel.Refresh();GetWindowRect(panel.hwnd(),&r);
  for(int y=0;y<r.bottom-r.top;y+=4) for(int x=0;x<r.right-r.left;x+=4)
    SendMessageW(panel.hwnd(),WM_LBUTTONUP,0,MAKELPARAM(x,y));
  assert(selections>0);
  panel.ShowWindow(SW_HIDE);assert(!IsWindowVisible(panel.hwnd()));
  panel.DestroyWindow();
}
