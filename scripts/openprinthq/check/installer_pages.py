# installer_pages.py INSTALLER OUT [no|yes] [release|beta|nightly] [stop]   Windows, in an account that may install: clicks through the installer on a desktop of its own, a picture of each page
import ctypes, sys, time, struct, os
from ctypes import wintypes as w
u,k,g=ctypes.WinDLL("user32",use_last_error=True),ctypes.WinDLL("kernel32",use_last_error=True),ctypes.WinDLL("gdi32",use_last_error=True); P=ctypes.c_void_p
for f,a,r in ((u.CreateDesktopExW,[w.LPCWSTR,P,P,w.DWORD,w.DWORD,P,w.ULONG,P],P),(u.SetThreadDesktop,[P],w.BOOL),(u.GetWindowTextW,[P,w.LPWSTR,ctypes.c_int],ctypes.c_int),(u.GetClassNameW,[P,w.LPWSTR,ctypes.c_int],ctypes.c_int),
  (u.SendMessageTimeoutW,[P,w.UINT,P,P,w.UINT,w.UINT,P],P),(u.PostMessageW,[P,w.UINT,P,P],w.BOOL),(u.GetDlgItem,[P,ctypes.c_int],P),(u.GetDlgCtrlID,[P],ctypes.c_int),(u.GetWindowLongW,[P,ctypes.c_int],ctypes.c_long),(u.IsWindowEnabled,[P],w.BOOL),(u.PrintWindow,[P,P,w.UINT],w.BOOL),
  (u.GetWindowRect,[P,P],w.BOOL),(g.CreateCompatibleDC,[P],P),(g.CreateDIBSection,[P,P,w.UINT,P,P,w.DWORD],P),(g.SelectObject,[P,P],P),
  (k.CreateProcessW,[w.LPCWSTR,w.LPWSTR,P,P,w.BOOL,w.DWORD,P,w.LPCWSTR,P,P],w.BOOL)): f.argtypes=a; f.restype=r
CB=ctypes.WINFUNCTYPE(w.BOOL,P,P); u.EnumDesktopWindows.argtypes=[P,CB,P]; u.EnumChildWindows.argtypes=[P,CB,P]
desk=u.CreateDesktopExW("ophq-pages",None,None,0,0x10000000,None,20480,None); print("desktop",bool(desk),"mine",bool(u.SetThreadDesktop(desk)))
class SI(ctypes.Structure): _fields_=[("cb",w.DWORD),("r",w.LPWSTR),("desktop",w.LPWSTR),("title",w.LPWSTR),*((n,w.DWORD) for n in "abcdefgh"),("show",w.WORD),("n",w.WORD),("r2",P),("i",P),("o",P),("e",P)]
class PI(ctypes.Structure): _fields_=[("process",P),("thread",P),("pid",w.DWORD),("tid",w.DWORD)]
def text(h,f=u.GetWindowTextW): b=ctypes.create_unicode_buffer(2000); f(h,b,2000); return b.value
def seen_by_a_person(h): return u.GetWindowLongW(h,-16)&0x10000000    # IsWindowVisible says no to everything where nobody is signed in
def tops():
    o=[]; u.EnumDesktopWindows(desk,CB(lambda h,l:(o.append(h) if seen_by_a_person(h) and text(h,u.GetClassNameW)=="#32770" else None,True)[1]),None); return o
def kids(h):
    o=[]; u.EnumChildWindows(h,CB(lambda c,l:(o.append(c) if seen_by_a_person(c) else None,True)[1]),None); return o
def send(h,m,a=0,b=0): r=P(); u.SendMessageTimeoutW(h,m,a,b,2,5000,ctypes.byref(r)); return r.value or 0
def picture(h,file):
    r=w.RECT(); u.GetWindowRect(h,ctypes.byref(r)); x,y=r.right-r.left,r.bottom-r.top; head=struct.pack("<IiiHHIIiiII",40,x,y,1,32,0,x*y*4,0,0,0,0)
    m=g.CreateCompatibleDC(None); px=P(); b=g.CreateDIBSection(m,ctypes.create_string_buffer(head,60),0,ctypes.byref(px),None,0); g.SelectObject(m,b)
    drawn=u.PrintWindow(h,m,0); g.GdiFlush(); data=ctypes.string_at(px,x*y*4); print("   drawn",drawn,len(set(data)),"values")
    open(file,"wb").write(b"BM"+struct.pack("<IHHI",54+len(data),0,0,54)+head+data)
exe,out=map(os.path.abspath,sys.argv[1:3]); want=[x for x in sys.argv[3:] if x!="stop"]
WANT={"yes":"Yes, update","no":"No, ask","release":"Release","beta":"Beta","nightly":"Nightly"}
s,q=SI(),PI(); s.cb=ctypes.sizeof(s); s.desktop="ophq-pages"
if not k.CreateProcessW(exe,None,None,None,False,0,None,None,ctypes.byref(s),ctypes.byref(q)): raise ctypes.WinError(ctypes.get_last_error())
seen=None; end=time.time()+230; n=0
while time.time()<end:
    time.sleep(1.5); t=tops()
    if not t:
        if n: print("closed"); break
        continue
    h=t[0]; said=[(u.GetDlgCtrlID(c),text(c)) for c in kids(h) if text(c)]
    nxt=u.GetDlgItem(h,1); label=text(nxt); key=str([x for x in said if x[0]!=1006])
    if key==seen and not u.IsWindowEnabled(nxt): continue
    if key!=seen:
        n+=1; print(f"== {n}: {text(h)}")
        for c in kids(h):
            if text(c): print("  ",u.GetDlgCtrlID(c),text(c)[:200],"[x]" if send(c,0xF0)&1 else "")
        for c in kids(h):
            if want and any(text(c).startswith(WANT[x]) for x in want): send(c,0xF5); print("   clicks",text(c))
        time.sleep(.5); u.RedrawWindow(P(h),None,None,0x185); time.sleep(.5); picture(h,os.path.join(out,f"page{n}.bmp")); seen=key
    if "stop" in sys.argv and n==3: print("   stops before it installs"); break
    if "inish" in label and u.IsWindowEnabled(nxt): print("   the last page"); break
    if u.IsWindowEnabled(nxt): print("   presses",label); u.PostMessageW(nxt,0xF5,None,None)
print("windows left:",[text(h) for h in tops()])
os.system("taskkill /f /im "+os.path.basename(exe))
import winreg
r=winreg.OpenKey(winreg.HKEY_CURRENT_USER,"Software\\OpenPrintHQ"); i=0
while True:
    try: print("registry",winreg.EnumValue(r,i)[:2]); i+=1
    except OSError: break
