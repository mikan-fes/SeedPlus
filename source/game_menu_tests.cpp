// Native menu integration against a disposable window, never AsfPc.exe.
#include <windows.h>
#include <stdio.h>
#include <string>
#include "GameMenuIntegration.h"
GameMenuIntegration integration;
int selection=2, invoked=0, settingsOpened=0;
bool turns=false;
void Require(bool ok,const char* label){if(!ok){fprintf(stderr,"FAIL %s (%lu)\n",label,GetLastError());ExitProcess(1);}}
LRESULT CALLBACK Owner(HWND w,UINT m,WPARAM wp,LPARAM lp){
 if(m==GameMenu::kUnfixedMessage || m==GameMenu::kFixedMessage){
  Require((HWND)wp==integration.GameWindow(),"event game identity");
  selection=m==GameMenu::kUnfixedMessage?1:3;integration.SetSelectedMode(selection);++invoked;return 0;
 }
 if(m==GameMenu::kRemainingTurnsMessage){turns=!turns;integration.SetRemainingTurnsEnabled(turns);++invoked;return 0;}
 if(m==GameMenu::kOverlaySettingsMessage){Require((HWND)wp==integration.GameWindow(),"settings game identity");++settingsOpened;++invoked;return 0;}
 if(m==GameMenu::kExitToolMessage){turns=false;integration.Shutdown();++invoked;return 0;}
 return DefWindowProcW(w,m,wp,lp);
}
LRESULT CALLBACK Fixture(HWND w,UINT m,WPARAM wp,LPARAM lp){
 if(m==WM_ENTERMENULOOP)SetPropW(w,L"MenuActive",(HANDLE)1);
 if(m==WM_EXITMENULOOP)RemovePropW(w,L"MenuActive");
 if(m==WM_APP+200){HMENU bar=GetMenu(w);TrackPopupMenuEx(GetSubMenu(bar,GetMenuItemCount(bar)-1),TPM_LEFTALIGN,100,100,w,NULL);return 0;}
 if(m==WM_COMMAND && LOWORD(wp)==0xD000){SetPropW(w,L"OriginalCommand",(HANDLE)1);return 0;}
 if(m==WM_CLOSE){DestroyWindow(w);return 0;}
 if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
 return DefWindowProcW(w,m,wp,lp);
}
void Pump(){MSG msg;while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
void Pick(HWND game,int item){
 const int expected=invoked+(item>=0?1:0);
 PostMessageW(game,WM_APP+200,0,0);
 for(int i=0;i<100 && !GetPropW(game,L"MenuActive");++i){Pump();Sleep(10);}
 Require(GetPropW(game,L"MenuActive")!=NULL,"popup opened");
 if(item<0)PostMessageW(game,WM_KEYDOWN,VK_ESCAPE,0);
 else {for(int i=0;i<=item;++i)PostMessageW(game,WM_KEYDOWN,VK_DOWN,0);PostMessageW(game,WM_KEYDOWN,VK_RETURN,0);}
 for(int i=0;i<100 && GetPropW(game,L"MenuActive");++i){Pump();Sleep(10);}
 for(int i=0;i<200 && invoked<expected;++i){Pump();Sleep(10);}
}
int main(int argc,char** argv){
 WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(NULL);cls.lpszClassName=L"SeedPlus.MenuFixture";cls.lpfnWndProc=Fixture;RegisterClassW(&cls);
 if(argc>1){
  HMENU bar=NULL;if(std::string(argv[1])=="--menu"){bar=CreateMenu();HMENU popup=CreatePopupMenu();AppendMenuW(popup,MF_STRING,0xD000,L"Existing");AppendMenuW(bar,MF_POPUP,(UINT_PTR)popup,L"Original");}
  HWND w=CreateWindowW(cls.lpszClassName,L"SeedPlus menu test",WS_OVERLAPPEDWINDOW,0,0,320,140,NULL,bar,cls.hInstance,NULL);ShowWindow(w,SW_SHOWNOACTIVATE);
  MSG msg;while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}return 0;
 }
 cls.lpszClassName=L"SeedPlus.MenuTestOwner";cls.lpfnWndProc=Owner;RegisterClassW(&cls);
 HWND owner=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,NULL,cls.hInstance,NULL);
 Require(!IsWindowVisible(owner),"owner never visible");
 for(bool existing:{false,true}){
  selection=2;invoked=0;settingsOpened=0;turns=false;integration.SetOwner(owner);
  wchar_t file[MAX_PATH];GetModuleFileNameW(NULL,file,MAX_PATH);
  std::wstring command=L"\""+std::wstring(file)+(existing?L"\" --menu":L"\" --empty");
  STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
  Require(CreateProcessW(NULL,&command[0],NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi),"create fixture");
  HANDLE job=CreateJobObjectW(NULL,NULL);JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits));AssignProcessToJobObject(job,pi.hProcess);
  auto result=GameMenuIntegration::PollResult::Waiting;
  for(int i=0;i<100 && result!=GameMenuIntegration::PollResult::Connected;++i){result=integration.Poll(pi.dwProcessId);Pump();Sleep(10);}
  Require(result==GameMenuIntegration::PollResult::Connected,"menu attach");
  HWND game=integration.GameWindow();HMENU bar=GetMenu(game);HMENU popup=GetSubMenu(bar,GetMenuItemCount(bar)-1);
  wchar_t label[80];GetMenuStringW(bar,GetMenuItemCount(bar)-1,label,80,MF_BYPOSITION);Require(wcscmp(label,L"乱数設定(&R)")==0,"parent title");
  Require(GetMenuItemCount(popup)==7,"five commands and two separators");
  const wchar_t* labels[]={L"乱数非固定",L"新・乱数固定",L"残りターン固定",L"残りターン固定の表示設定...",L"ツールの終了"};
  const int positions[]={0,1,3,4,6};
  for(int i=0;i<5;++i){GetMenuStringW(popup,positions[i],label,80,MF_BYPOSITION);Require(wcscmp(label,labels[i])==0,"submenu label");Require(!(GetMenuState(popup,positions[i],MF_BYPOSITION)&MF_CHECKED),"initially unchecked");}
  Require((GetMenuState(popup,2,MF_BYPOSITION)&MF_SEPARATOR)&&(GetMenuState(popup,5,MF_BYPOSITION)&MF_SEPARATOR),"separators");
  for(int i=0;i<4;++i)integration.Poll(0);
  Require(GetMenuItemCount(bar)==(existing?2:1),"no duplicate menu");
  Pick(game,-1);Require(invoked==0 && selection==2,"cancel does not select");
  Pick(game,0);Require(invoked==1 && selection==1,"real native unfixed event");
  Require((GetMenuState(popup,0,MF_BYPOSITION)&MF_CHECKED) && !(GetMenuState(popup,1,MF_BYPOSITION)&MF_CHECKED),"unfixed check only");
  Pick(game,1);Require(invoked==2 && selection==3,"real native fixed event");
  Require(!(GetMenuState(popup,0,MF_BYPOSITION)&MF_CHECKED) && (GetMenuState(popup,1,MF_BYPOSITION)&MF_CHECKED),"fixed check only");
  if(existing){SendMessageW(game,WM_COMMAND,0xD000,0);Require(GetPropW(game,L"OriginalCommand")!=NULL,"original game command remains usable");}
  Pick(game,2);Require(invoked==3 && turns && (GetMenuState(popup,3,MF_BYPOSITION)&MF_CHECKED),"turns toggle on");
  Require(GetMenuState(popup,1,MF_BYPOSITION)&MF_CHECKED,"turns independent of RNG selection");
  Pick(game,3);Require(invoked==4 && settingsOpened==1 && turns && selection==3 && !(GetMenuState(popup,4,MF_BYPOSITION)&MF_CHECKED),"overlay settings invoked without altering checks");
  Pick(game,0);Require(turns && (GetMenuState(popup,3,MF_BYPOSITION)&MF_CHECKED),"unfixed preserves turns check");
  Pick(game,1);Require(turns && (GetMenuState(popup,3,MF_BYPOSITION)&MF_CHECKED) && (GetMenuState(popup,1,MF_BYPOSITION)&MF_CHECKED),"fixed and turns checked together");
  Pick(game,2);Require(invoked==7 && !turns && !(GetMenuState(popup,3,MF_BYPOSITION)&MF_CHECKED),"turns toggle off");
  Pick(game,2);Require(turns,"turns enabled before exit");
  Pick(game,4);Require(invoked==9 && !turns && !integration.MenuPresent(),"exit resets turns and detaches menu");
  Require(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT,"tool exit leaves game alive");
  Require(existing?GetMenuItemCount(GetMenu(game))==1:GetMenu(game)==NULL,"original menu restored");
  Require(integration.Poll(pi.dwProcessId)==GameMenuIntegration::PollResult::Connected,"restart attaches");
  popup=GetSubMenu(GetMenu(game),GetMenuItemCount(GetMenu(game))-1);
  Require(!(GetMenuState(popup,3,MF_BYPOSITION)&MF_CHECKED),"restart resets turns");
  Require(!(GetMenuState(popup,0,MF_BYPOSITION)&MF_CHECKED) && !(GetMenuState(popup,1,MF_BYPOSITION)&MF_CHECKED),"restart resets selection");
  PostMessageW(game,WM_CLOSE,0,0);Require(WaitForSingleObject(pi.hProcess,5000)==WAIT_OBJECT_0,"fixture stopped");
  Require(integration.Poll(0)==GameMenuIntegration::PollResult::Exited,"game exit detected");integration.Shutdown();
  CloseHandle(pi.hThread);CloseHandle(pi.hProcess);CloseHandle(job);
 }
 DestroyWindow(owner);
 puts("PASS: real native menu events, labels, initial state, exclusive checks, cancel, ID collisions, existing menus, exit, restart, game termination");return 0;
}
