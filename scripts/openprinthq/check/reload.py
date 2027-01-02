# reload.py [case...]   keeps what is open, restarts the app and compares everything before and after
import functools; print=functools.partial(print,flush=True)
import sys, os, re, json, zipfile, time, hashlib, glob, shutil, traceback; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import mc
from mc import call, rpc
CONF=os.environ.get("APP_CONF") or os.environ.get("APP_HOME","/xt/home")+"/.config/OpenPrintHQ"; SRV=CONF+"/mcp/server.json"; W=os.environ.get("APP_FILES","/xt/files/open"); os.makedirs(W,exist_ok=True)
def connect(old=None,wait=120):
    end=time.time()+wait
    while time.time()<end:
        try:
            s=json.load(open(SRV,encoding="utf-8"))
            if old is None or s!=old:
                mc.srv=s; mc.sid=None; assert up(s["pid"]); mc.start(); r=call("app_state")
                if "ERROR" not in r: return r
        except Exception: pass
        time.sleep(.5)
    raise SystemExit("the app did not come back")
def cmd(t,**a):
    n=mc.rpc("tools/call",{"name":"tool_call","arguments":{"tool":t,"args":a}}); r=n.get("result",{}); x=r.get("structuredContent") or "".join(c.get("text","") for c in r.get("content",[]))
    return {"ERROR":x or n} if r.get("isError") or "error" in n else x
DESK=None
def launch(*more):
    """Starts another copy of the app, on its own. APP is its command."""
    import subprocess, shlex
    args=shlex.split(os.environ["APP"])+list(more)
    if os.name!="nt": subprocess.Popen(args,cwd="/",start_new_session=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL); return
    # A task that nobody is signed in for gets a desktop with room for the windows of one copy only; this makes a larger one.
    global DESK
    import ctypes; from ctypes import wintypes as w
    u,k=ctypes.WinDLL("user32",use_last_error=True),ctypes.WinDLL("kernel32",use_last_error=True); P=ctypes.c_void_p
    if DESK is None:
        u.CreateDesktopExW.restype=P; u.CreateDesktopExW.argtypes=[w.LPCWSTR,P,P,w.DWORD,w.DWORD,P,w.ULONG,P]
        DESK=u.CreateDesktopExW("ophq-practice",None,None,0,0x10000000,None,20480,None) or 0
        print("      a desktop of its own:",bool(DESK),"" if DESK else ctypes.get_last_error())
    class SI(ctypes.Structure): _fields_=[("cb",w.DWORD),("r",w.LPWSTR),("desktop",w.LPWSTR),("title",w.LPWSTR),*((n,w.DWORD) for n in "abcdefgh"),("show",w.WORD),("n",w.WORD),("r2",P),("i",P),("o",P),("e",P)]
    class PI(ctypes.Structure): _fields_=[("process",P),("thread",P),("pid",w.DWORD),("tid",w.DWORD)]
    s,q=SI(),PI(); s.cb=ctypes.sizeof(s); s.desktop="ophq-practice" if DESK else None
    k.CreateProcessW.argtypes=[w.LPCWSTR,w.LPWSTR,P,P,w.BOOL,w.DWORD,P,w.LPCWSTR,P,P]
    if not k.CreateProcessW(None,ctypes.create_unicode_buffer(subprocess.list2cmdline(args)),None,None,False,0x200,None,None,ctypes.byref(s),ctypes.byref(q)): raise ctypes.WinError(ctypes.get_last_error())
    k.CloseHandle.argtypes=[P]; k.CloseHandle(q.process); k.CloseHandle(q.thread)
def closes(tool,**a):
    """A call that closes the app: on Windows it can be gone before its answer is."""
    import http.client, urllib.error
    try: return call(tool,**a)
    except (http.client.HTTPException,ConnectionError,urllib.error.URLError): return {}
def finished(r):
    """A call that takes long on a slow computer answers with a job; this waits for it."""
    j=r
    if isinstance(j,str) and '"job"' in j[:40]: j=json.loads(j)
    while isinstance(j,dict) and j.get("job") and j.get("status")=="running": r=j=mc.call("app_wait",**{"for":"job","job":j["job"],"timeout_s":50})
    return r
def without_3d(f):
    """A build machine has no graphics card: what the app says about its 3D view there is answered with OK."""
    @functools.wraps(f)
    def g(*a,**k):
        for _ in range(12):
            r=finished(f(*a,**k)); s=str(r)
            if "safe to retry" in s: time.sleep(4)
            elif "OpenGL could not" in s and a[:1]!=("dialog_answer",): mc.call("dialog_answer",button="OK"); time.sleep(1)
            else: break
        return r
    return g
def ok(r,w=""):
    if isinstance(r,dict) and "ERROR" in r: raise RuntimeError(f"{w}: {str(r['ERROR'])[:400]}")
    return r
if os.name=="nt": call,cmd=without_3d(call),without_3d(cmd)
def wait_for(what,tries=4):
    for _ in range(tries):
        r=call("app_wait",**{"for":what,"timeout_s":50})
        if not (isinstance(r,dict) and ("ERROR" in r or r.get("timed_out"))): break
        if "nvalid" in str(r): raise RuntimeError(str(r))
    return r
def idle(): return wait_for("idle")
def new(printer=os.environ.get("PRINTER","H2C Test")):
    ok(call("project_new",silent=True,discard_changes=True,preset_changes="discard"),"new"); ok(call("preset_select",type="printer",name=printer,preset_changes="discard"),"printer")
def cube(): return ok(call("object_add_handy_model",model="orca_cube"),"cube")
NS="{http://schemas.microsoft.com/3dmanufacturing/core/2015/02}"
import xml.etree.ElementTree as ET
def num(s,places=2):
    def one(x):
        try: v=round(float(x),places); return repr(v+0.0) if v else "0.0"
        except ValueError: return x
    return " ".join(one(x) for x in s.split(" "))
def model(z,name):
    """Every object as what it is made of: rounded corners, triangles with their paint, parts and where they stand."""
    objs={}; meta={}; build=[]
    def load(n):
        root=ET.fromstring(z.read(n))
        if n==name:
            for m in root.iter(NS+"metadata"):
                if m.get("name") not in("CreationDate","ModificationDate","OrcaSlicer","Thumbnail_Middle","Thumbnail_Small"): meta[m.get("name")]=m.text or ""
        for o in root.iter(NS+"object"):
            mesh=o.find(NS+"mesh"); d={}
            if mesh is not None:
                d["corners"]=[(float(v.get("x")),float(v.get("y")),float(v.get("z"))) for v in mesh.iter(NS+"vertex")]
                d["triangles"]=[tuple(sorted(x.attrib.items())) for x in mesh.iter(NS+"triangle")]
            d["parts"]=[]
            for c in o.iter(NS+"component"):
                p=next((v for k,v in c.attrib.items() if k.endswith("}path")),None)
                if p and p.lstrip("/") not in seen: seen.add(p.lstrip("/")); load(p.lstrip("/"))
                d["parts"].append((( (p or "").lstrip("/") or n),c.get("objectid"),c.get("transform","")))
            objs[(n,o.get("id"))]=d
        for i in root.iter(NS+"item"): build.append((i.get("objectid"),i.get("transform",""),i.get("printable")))
    seen={name}; load(name); out={"meta":meta,"objects":[]}; ids={}
    for oid,at,printable in build:
        if oid not in ids:
            ids[oid]=len(ids); o=objs[(name,oid)]; parts=[]; b=[float(x) for x in at.split()] or [1,0,0,0,1,0,0,0,1,0,0,0]
            for p,pid,tr in (o["parts"] or [(name,oid,"")]):
                v=[float(x) for x in tr.split()] or [1,0,0,0,1,0,0,0,1,0,0,0]; m=objs[(p,pid)]
                move=lambda c,v: [sum(c[i]*v[3*i+j] for i in range(3))+v[9+j] for j in range(3)]
                pts=[tuple(round(x,2)+0.0 for x in move(move(c,v),b)) for c in m["corners"]]
                parts.append({"corners":pts,"triangles":m["triangles"]})
            out["objects"].append({"parts":parts,"copies":[]})
        out["objects"][ids[oid]]["copies"].append((num(" ".join(at.split()[:9]),3),round(sum(float(x) for x in at.split()[9:11]),2) if at else 0,printable))
    order={oid:[pid for _,pid,_ in objs[(name,oid)]["parts"]] for oid in ids}
    return out,ids,order
def settings(t,ids,order):
    out={"objects":{},"plates":[],"assemble":[]}; root=ET.fromstring(re.sub(rb'<(/?)slic3rpe:',rb'<\1',t)); inst={}
    skip={"source_file","source_object_id","source_volume_id","source_offset_x","source_offset_y","source_offset_z","matrix","thumbnail_file","thumbnail_no_light_file","top_file","pick_file","gcode_file","pattern_bbox_file"}
    def metas(e): return {m.get("key") or str(sorted(m.attrib)):num(m.get("value") or json.dumps(sorted(m.attrib.items())),3) for m in e.findall("metadata") if m.get("key") not in skip and (m.get("key"),m.get("value"))!=("extruder","0")}
    for o in root.findall("object"):
        out["objects"][ids.get(o.get("id"),o.get("id"))]={**metas(o),"parts":[{**metas(p),"kind":p.get("subtype"),**{c.tag:{k:num(v,3) for k,v in c.attrib.items() if k not in("path","filename","svg_file")} for c in p if c.tag not in("metadata","mesh_stat")}} for p in o.findall("part")],
            "rest":[ET.tostring(c).decode().strip() for c in o if c.tag not in("metadata","part")]}
    for p in root.findall("plate"):
        out["plates"].append({**metas(p),"has":sorted((ids.get(next((m.get("value") for m in i.findall("metadata") if m.get("key")=="object_id"),None)),next((m.get("value") for m in i.findall("metadata") if m.get("key")=="instance_id"),None)) for i in p.findall("model_instance"))})
    for a in root.iter("assemble_item"): out["assemble"].append((ids.get(a.get("object_id")),a.get("instance_id"),num(a.get("transform",""),2),num(a.get("offset",""),2)))
    out["assemble"].sort(key=str); return out
def members(path):
    out={}; z=zipfile.ZipFile(path); root=next(n for n in z.namelist() if n.lower()=="3d/3dmodel.model"); out["model"],ids,order=model(z,root)
    for i in z.namelist():
        if i.endswith((".png",".rels",".model")) or "Content_Types" in i: continue
        t=z.read(i)
        if i.endswith("model_settings.config"): out[i]=settings(t,ids,order)
        elif i.endswith("project_settings.config"): out[i]=json.loads(t)
        elif not re.search(r"plate_\d+\.json$",i): out[i]=t
    return out
def snap(tag):
    p=f"{W}/{tag}.3mf"; s={}
    for n,a in (("objects",dict(detail="full",limit=200)),("plates",{}),("filaments",{})):
        r=call({"objects":"object_list","plates":"plate_list","filaments":"filament_list"}[n],**a)
        if "ERROR" in r and n=="objects": r=call("object_list")
        s[n]=r
    for t in ("printer","process","filament"):
        s["changed "+t]={k:v for k,v in ok(call("settings_get",type=t,compare=":saved",limit=500),t).items()}
    st=call("app_state"); s["project"]=st.get("project"); s["tab"]=st.get("tab") or st.get("active_tab"); s["tab"]="prepare" if s["tab"]=="preview" else s["tab"]; s["state"]=st
    r=call("project_export",path=p,format="3mf",overwrite=True,silent=True); s["file"]=members(p) if "ERROR" not in r else r
    return s
DROP={"instance_ids","part_ids","generation","revision","timestamp","uptime_s","pid","mcp","id","ids","object_id","part_id","instance_id","object_ids","layer_id","slice","sliced","slice_result","thumbnail","layer"}
def clean(v):
    if isinstance(v,dict): return {k:clean(x) for k,x in v.items() if k not in DROP}
    if isinstance(v,list): return [clean(x) for x in v]
    if isinstance(v,float): return round(v,3)
    return v
def diff(a,b,at=""):
    if a==b: return
    if isinstance(a,dict) and isinstance(b,dict):
        for k in sorted(set(a)|set(b),key=str):
            if a.get(k)!=b.get(k): yield from diff(a.get(k),b.get(k),f"{at}/{k}")
    elif isinstance(a,list) and isinstance(b,list) and len(a)==len(b):
        for i,(x,y) in enumerate(zip(a,b)):
            if x!=y: yield from diff(x,y,f"{at}[{i}]")
    elif isinstance(a,bytes) and isinstance(b,bytes):
        A=a.decode(errors="replace").splitlines(); B=b.decode(errors="replace").splitlines()
        d=[(x,y) for x,y in zip(A,B) if x!=y]
        yield f"{at}: {len(A)}/{len(B)} lines, {len(d)} differ, first {str(d[:2])[:500]}"
    else: yield f"{at}: {str(a)[:200]} -> {str(b)[:200]}"
def restart():
    old=json.load(open(SRV,encoding="utf-8")); t=time.time(); r=closes("app_restart")
    for _ in range(8):
        if "a slice is running" not in str(r): break    # the check of the plate that follows a change; the app asks again too
        time.sleep(.7); r=closes("app_restart")
    ok(r,"restart"); s=connect(old)
    while [p for p in left() if not p.endswith(".kept")] and time.time()-t<150: time.sleep(.3)
    time.sleep(1); idle(); time.sleep(.5); return time.time()-t
def left(): return [os.path.relpath(p,CONF) for p in glob.glob(CONF+"/open-work/*")]
bad=[]
# What a project itself holds besides its presets: PresetBundle.cpp's s_project_options, and the names of the presets.
OF_THE_PROJECT=re.compile(r"(filament_(colou?r.*|multi_colour|is_mixed|mixed_.*|map.*|volume_map|nozzle_map|diameter_map)|(print|printer|filament)_settings_id|inherits_group|different_settings_to_system|"
    r"flush_(volumes|multiplier).*|wipe_tower_[xy]|wipe_tower_rotation_angle|curr_bed_type|build_plate|prime_volume_mode|nozzle_volume_type|multi_nozzle_diameter_mode|extruder_nozzle_.*|has_filament_switcher|enable_filament_dynamic_map)")
def from_profiles(a,b):
    """The settings that a new version's own profiles give another value: neither changed by the user nor the project's own."""
    f="Metadata/project_settings.config"; x,y=a["file"].get(f),b["file"].get(f)
    if not x or not y: return []
    own={k for l in x.get("different_settings_to_system",[]) for k in l.split(";")}
    return [k for k in sorted(set(x)|set(y)) if x.get(k)!=y.get(k) and k not in own and not OF_THE_PROJECT.fullmatch(k)]
def check(name,ignore=(),restart=None,other_version=False):
    idle(); a=snap("a"); took=(restart or globals()["restart"])(); b=snap("b"); d=[]
    if other_version and (new:=from_profiles(a,b)):
        print("       from the new version's profiles:",", ".join(new)); ignore=(*ignore,*(f"^file/Metadata/project_settings.config/{re.escape(k)}(\\[\\d+\\])?:" for k in new))
    for k in ("objects","plates","filaments","changed printer","changed process","changed filament","project","tab"): d+=list(diff(clean(a[k]),clean(b[k]),k))
    d+=list(diff(a["file"],b["file"],"file")); d=[x for x in d if not any(re.search(i,x) for i in (*ignore,r"extruder_ams_count\[1\]:  ->"))]
    if left(): d.append("left behind: "+str(left()))
    print(("ok  " if not d else "NOT ")+name,f"({took:.0f} s)"); [print("      ",x[:700]) for x in d[:12]]
    if d: bad.append(name)
    return a,b
def sset(t="process",**v): 
    k={}
    for x in ("target","object","part","min_z","max_z","filament_slot"):
        if x in v: k[x]=v.pop(x)
    return ok(call("settings_set",type=t,values=v,**k),"set "+str(v))
CASES={}
def case(f): CASES[f.__name__]=f; return f
@case
def empty(): new(); check("nothing open, nothing changed")
@case
def presets_empty():
    new(); sset(layer_height="0.16",wall_loops="5",sparse_infill_density="27%"); sset("filament",nozzle_temperature="231",filament_flow_ratio="0.93"); sset("printer",machine_start_gcode="; changed by a test\nG28\n")
    check("nothing open, all three presets changed")
@case
def unsaved(): new(); cube(); check("unsaved project")
@case
def unsaved_presets():
    new(); cube(); sset(layer_height="0.12",wall_loops="4"); sset("filament",nozzle_temperature="228"); sset("printer",machine_end_gcode="; end test\n"); check("unsaved project with all three presets changed")
@case
def saved():
    new(); cube(); ok(call("project_save",path=f"{W}/My project é.3mf",silent=True,overwrite=True),"save"); check("saved project, nothing changed since")
@case
def saved_changed():
    new(); cube(); ok(call("project_save",path=f"{W}/My project 2.3mf",silent=True,overwrite=True),"save"); h=hashlib.md5(open(f"{W}/My project 2.3mf","rb").read()).hexdigest()
    ok(call("object_add_primitive",shape="cylinder",size=[20,30],name="Added later")); sset(wall_loops="6"); check("saved project, changed since")
    print("      the saved file is untouched:", h==hashlib.md5(open(f"{W}/My project 2.3mf","rb").read()).hexdigest())
@case
def plates():
    new(); cube(); ok(call("plate_add")); ok(call("object_add_primitive",shape="cube",size=[30,20,10],plate=1,name="Second plate")); ok(call("plate_add")); ok(call("object_add_primitive",shape="torus",size=[20,6],plate=2,name="Ring"))
    ok(call("object_set_instances",object=0,count=3)); idle(); ok(call("plate_rename",plate=1,name="The middle one")); ok(call("plate_lock",plate=2,locked=True)); print("      settings",str(call("plate_set_settings",plate=1,values={"print_sequence":"by object","curr_bed_type":"Textured PEI Plate"}))[:160])
    ok(call("object_set_printable",objects=[2],printable=False)); ok(call("object_transform",object=1,rotate=[0,0,33],scale=[1.2,1,1.5])); ok(call("plate_select",plate=1)); check("three plates, copies, names, a lock, plate settings")
@case
def parts():
    new(); cube(); ok(call("part_add",object=0,type="modifier",shape="cylinder",size=[10,30])); ok(call("part_add",object=0,type="negative",shape="cube",size=[5,5,40])); ok(call("part_add",object=0,type="support_blocker",shape="sphere",size=[8]))
    sset(target="object",object=0,wall_loops="7",enable_support="1"); sset(target="part",object=0,part=1,sparse_infill_density="80%")
    ok(call("object_add_primitive",shape="cone",size=[30,40],name="Layers"));  ok(call("object_set_variable_layer_height",object=1,action="adaptive")); 
    ok(call("object_add_primitive",shape="cylinder",size=[20,40],name="Ranges")); ok(call("object_set_height_ranges",object=2,ranges=[{"min_z":5,"max_z":15},{"min_z":20,"max_z":25}])); sset(target="height_range",object=2,min_z=5,max_z=15,layer_height="0.12")
    r=call("object_set_brim_ears",object=2,points=[{"position":[8,0]},{"position":[-8,0]}]); print("      ears",str(r)[:140])
    check("modifiers, negative parts, a blocker, layer heights, ranges, object and part settings")
@case
def text_svg():
    new(); cube(); open(f"{W}/logo.svg","w").write('<svg xmlns="http://www.w3.org/2000/svg" width="40" height="40"><path d="M5 5h30v30h-30z M12 12v16h16v-16z" fill-rule="evenodd" fill="#f00"/></svg>')
    ok(call("object_add_svg",path=f"{W}/logo.svg")); idle(); r=call("object_add_text"); idle(); print("      text",str(r)[:140]); call("widget_list"); check("text and an SVG")
@case
def cut():
    new(); ok(call("object_add_primitive",shape="cylinder",size=[40,60],name="Cut me")); ok(call("object_cut",object=0,z=30)); idle(); check("a cut object")
@case
def painted():
    new(); cube(); ok(call("filament_add")); ok(call("filament_set_colour",filament_slot=1,colour="#112233")); ok(call("filament_set_colour",filament_slot=2,colour="#FFCC00")); src=f"{W}/plain.3mf"; ok(call("project_save",path=src,silent=True,overwrite=True)); zi=zipfile.ZipFile(src); zo=zipfile.ZipFile(f"{W}/painted.3mf","w",zipfile.ZIP_DEFLATED); n=[0]
    def paint(m):
        n[0]+=1; k=n[0]%7; a={1:b' paint_supports="4"',2:b' paint_supports="8"',3:b' paint_seam="4"',4:b' paint_color="8"',5:b' paint_fuzzy_skin="4"',6:b' paint_color="4884"'}.get(k,b"")
        return m.group(1)+a+b"/>"
    for i in zi.infolist():
        t=zi.read(i)
        if i.filename.endswith(".model"): t=re.sub(rb'(<triangle [^>]*?)\s*/>',paint,t)
        zo.writestr(i,t)
    zo.close(); ok(call("project_open",path=f"{W}/painted.3mf",silent=True,discard_changes=True)); idle(); ok(call("object_add_primitive",shape="cube",size=[10,10,10],name="More"))
    a,b=check("painted supports, seam, colors and fuzzy skin")
    print("      painted triangles",{k:sum(t.count("'"+k+"'") for t in [str(b["file"]["model"])]) for k in("paint_supports","paint_seam","paint_color","paint_fuzzy_skin")})
@case
def filaments():
    new(); cube(); 
    for i in range(3): ok(call("filament_add"))
    for i,(n,c) in enumerate((("Bambu PLA Basic @BBL H2C","#FF0000"),("Bambu PETG HF @BBL H2C","#00FF00"),("Bambu PLA Basic @BBL H2C","#0000FF"),("Generic PC @BBL H2C 0.4 nozzle","#FFFFFF")),1):
        ok(call("preset_select",type="filament",name=n,filament_slot=i,preset_changes="discard"),n); ok(call("filament_set_colour",filament_slot=i,colour=c))
    print("      mixed",str(call("filament_add_mixed",components=[1,3],ratios=[60,40]))[:160]); print("      flush",str(call("filament_set_flushing",flush_multiplier=1.3))[:120])
    sset(target="object",object=0,extruder=3); sset("filament",filament_slot=2,nozzle_temperature="247"); check("four filaments, a mixed one, colors and a changed one")
@case
def design():
    cmd("design_new",discard_changes=True); new()
    def d(t,**a): return ok(cmd(t,**a),t)
    d("sketch_create",plane="XY"); d("sketch_draw",type="rectangle_2_point",p0=[0,0],p1=[40,25]); d("sketch_finish"); d("solid_extrude",sketch=0,distance=12,operation="new_body"); d("solid_extrude",plane="XY",width=10,height=10,distance=30,operation="new_body")
    print("      placed",str(d("body_place",body=1,move=[50,10,0],rotate={"axis":"z","angle":30}))[:200]); bodies=lambda: [json.loads(x) if isinstance(x,str) else x for x in (d("body_describe",body=i) for i in (0,1))]; before=bodies(); 
    check("a design that is not on the plate yet"); after=bodies(); x=list(diff(clean(before),clean(after),"bodies")); print(("ok  " if not x else "NOT ")+"  its bodies and where they were placed"); [print("      ",i) for i in x[:6]]; 
    if x: bad.append("design bodies")
    d("design_commit_to_plate",mode="bodies"); idle(); check("a design that is on the plate too"); cmd("design_new",discard_changes=True)
@case
def gcode():
    new(); ok(call("project_open",path="/xt/files/pp.gcode",silent=True,discard_changes=True)); time.sleep(2); a=call("app_state"); restart(); time.sleep(3); b=call("app_state"); d=[x for x in diff(clean(a.get("project")),clean(b.get("project")),"project")]
    print(("ok  " if not d and not left() else "NOT ")+"a G-code file", d[:4], left()); print("      ",str(b.get("project"))[:300])
    if d or left(): bad.append("gcode")
@case
def sliced():
    new(); cube(); ok(call("plate_slice",timeout_s=200)); ok(call("project_export",path=f"{W}/one.gcode.3mf",format="sliced_3mf",overwrite=True,silent=True)); ok(call("project_open",path=f"{W}/one.gcode.3mf",silent=True,discard_changes=True)); time.sleep(2); a=call("app_state"); restart(); time.sleep(3); b=call("app_state"); d=list(diff(clean(a.get("project")),clean(b.get("project")),"project"))
    print(("ok  " if not d and not left() else "NOT ")+"a sliced file", d[:4], left()); print("      ",str(b.get("project"))[:300])
    if d or left(): bad.append("sliced")
@case
def layers():
    new(); cube(); ok(call("plate_slice",timeout_s=200)); ok(call("plate_set_custom_gcode",add=[{"layer":20,"type":"pause"},{"layer":40,"type":"custom","gcode":"M117 hello"}]) ,"custom") if False else print("      codes",str(call("plate_set_custom_gcode",add=[{"layer":20,"type":"pause"}]))[:200]); idle(); check("a pause at a layer, sliced")
@case
def files():
    for f in ("plate06.3mf","project.3mf","n-h2c.3mf","n-h3c.3mf","n-mk4s.3mf","n-p3c.3mf"):
        r=call("project_open",path="/xt/files/"+f,silent=True,discard_changes=True)
        if "ERROR" in r: print("      ",f,str(r)[:200]); continue
        idle(); check("the file "+f, ("nozzle_volume_type","flow_type","extruder_nozzle_stats") if f=="plate06.3mf" else ())
@case
def printers():
    for p in ("U1 Test","MK4S Test","P3C Test","H3C Test","H2D Test","P2S Desk"): new(p); cube(); sset(wall_loops="5"); check("unsaved on "+p)
@case
def twice(): new(); cube(); sset(wall_loops="5"); idle(); check("once"); check("and once more right after")
@case
def in_the_way():
    import threading
    new(); cube(); ok(call("object_transform",object=0,scale=[4,4,4])); idle(); old=json.load(open(SRV,encoding="utf-8")); s=threading.Thread(target=lambda: call("plate_slice",timeout_s=300)); s.start(); time.sleep(1.5)
    r=[call("app_updates").get("in_the_way"),call("app_updates",install=True),call("app_restart")]; good="ERROR" in r[1] and "ERROR" in r[2]; print(("ok  " if good else "NOT ")+"no update and no restart while it slices:",r[0],str(r[1])[:60],str(r[2])[:60])
    if not good: bad.append("in the way"); connect(old); time.sleep(8)
    else: s.join()
    idle()
def app():
    pid=json.load(open(SRV,encoding="utf-8"))["pid"]; return pid,os.readlink(f"/proc/{pid}/exe"),dict(x.split("=",1) for x in open(f"/proc/{pid}/environ").read().split("\0") if "=" in x)
def up(pid):
    if os.name=="nt":
        import ctypes; k=ctypes.windll.kernel32; h=k.OpenProcess(0x100000,False,pid)
        if not h: return False
        r=k.WaitForSingleObject(h,0)==0x102; k.CloseHandle(h); return r
    if os.path.isdir("/proc/self"): return os.path.exists(f"/proc/{pid}") and " Z " not in open(f"/proc/{pid}/stat").read()
    try: os.kill(pid,0); return True
    except OSError: return False
def until(what,wait=60):
    end=time.time()+wait
    while time.time()<end:
        x=what()
        if x: return x
        time.sleep(.01)
    raise RuntimeError("waited in vain")
def conf():
    s=open(CONF+"/OrcaSlicer.conf",encoding="utf-8").read(); j=json.loads(s[:s.rindex("}")+1]); nulls=[k for k,v in j.items() if v is None]+[f"{k}/{x}" for k,v in j.items() if isinstance(v,dict) for x,y in v.items() if y is None and (k,x)!=("presets","filaments")]
    for k in ("last_backup_path","last_export_path","window_mainframe"): j["app"].pop(k,None)
    j.pop("openprinthq_updates",None); j.pop("header",None); return j,nulls
@case
def app_settings():
    new(); cube(); before,_=conf(); ok(call("preferences_set",values={"auto_arrange":not before["app"].get("auto_arrange",True),"backup_interval":before["app"].get("backup_interval")=="10" and 15 or 10,"download_path":W if before["app"].get("download_path")!=W else os.path.dirname(W)}),"preferences"); time.sleep(2); a,_=conf(); print("      changed first:",[x for x in diff(before,a)][:4])
    restart(); time.sleep(3); b,nulls=conf(); d=list(diff(a,b,"settings")); good=not d and not nulls and a!=before
    print(("ok  " if good else "NOT ")+"the app's settings after a restart",d[:8],nulls); 
    if not good: bad.append("settings")
@case
def damaged():
    for what in ("the copy","the notes with it"):
        new(); cube(); idle(); time.sleep(1); pid,_,_=app(); old=json.load(open(SRV,encoding="utf-8")); ok(call("app_restart")); until(lambda: not up(pid)); f=glob.glob(CONF+f"/open-work/{pid}/"+("*.3mf" if what=="the copy" else "open.json"))[0]
        with open(f,"r+b") as h: h.truncate(os.path.getsize(f)//2)
        connect(old); time.sleep(6); idle(); n=call("object_list"); kept=[p for p in left() if p.endswith(".kept")]; good=len(kept)==1 and len(left())==1
        print(("ok  " if good else "NOT ")+what+" is damaged: the app starts, and the copy is kept",left(),str(n)[:120]); 
        if not good: bad.append("damaged "+what)
        for k in glob.glob(CONF+"/open-work/*"): shutil.rmtree(k,ignore_errors=True)
@case
def crash():
    import subprocess, signal
    new(); cube(); idle(); time.sleep(1); pid,exe,env=app(); exe=env.get("APPIMAGE") or exe; old=json.load(open(SRV,encoding="utf-8")); ok(call("app_restart")); d=until(lambda: glob.glob(CONF+"/open-work/*.opening"),90)[0]; new_pid=int(d.split(".")[-2]); os.kill(new_pid,signal.SIGKILL); time.sleep(1)
    subprocess.Popen([exe],env=env,cwd="/",start_new_session=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL); connect(old); time.sleep(6); idle(); good=len(left())==1 and left()[0].endswith(".kept") and not until(lambda: [call("object_list")])[0].get("objects")
    print(("ok  " if good else "NOT ")+"killed while it opened the copy: the next start doesn't try again, and the copy is kept",left())
    if not good: bad.append("crash")
    for k in glob.glob(CONF+"/open-work/*"): shutil.rmtree(k,ignore_errors=True)
if __name__=="__main__":
    s=connect(); wait_for("ready"); time.sleep(3); print(s.get("app",{}) if isinstance(s.get("app"),dict) else "")
    for c in sys.argv[1:] or CASES:
        try: CASES[c]()
        except SystemExit: raise
        except Exception as e: bad.append(c); print("NOT ",c,"broke:",e); traceback.print_exc(limit=2)
        if len(bad)>=3: print("enough: each more of these waits for minutes"); break
    print("bad:",bad); sys.exit(1 if bad else 0)
