# r1.py [case...]   keeps what is open, restarts the app and compares everything before and after
import functools; print=functools.partial(print,flush=True)
import sys, os, re, json, zipfile, time, hashlib, glob, shutil, traceback; sys.path.insert(0,"/xt")
import mc
from mc import call, rpc
SRV="/xt/home/.config/OpenPrintHQ/mcp/server.json"; CONF="/xt/home/.config/OpenPrintHQ"; W="/xt/files/open"; os.makedirs(W,exist_ok=True)
def connect(old=None,wait=120):
    end=time.time()+wait
    while time.time()<end:
        try:
            s=json.load(open(SRV))
            if old is None or s!=old:
                mc.srv=s; mc.sid=None; mc.start(); r=call("app_state")
                if "ERROR" not in r: return r
        except Exception: pass
        time.sleep(.5)
    raise SystemExit("the app did not come back")
def ok(r,w=""):
    if isinstance(r,dict) and "ERROR" in r: raise RuntimeError(f"{w}: {str(r['ERROR'])[:400]}")
    return r
def idle(): call("app_wait",**{"for":"idle","timeout_s":120})
def new(printer="H2C Test"):
    ok(call("project_new",silent=True,discard_changes=True,preset_changes="discard"),"new"); ok(call("preset_select",type="printer",name=printer,preset_changes="discard"),"printer")
def cube(): return ok(call("object_add_handy_model",model="orca_cube"),"cube")
NOISE=("CreationDate","ModificationDate")
def members(path):
    out={}; z=zipfile.ZipFile(path)
    for i in z.namelist():
        if i.endswith((".png",".rels")) or "Content_Types" in i: continue
        t=z.read(i)
        if i.endswith(".model"):
            t=re.sub(rb'p:UUID="[^"]*"',b"",t); t=re.sub(rb'<metadata name="(CreationDate|ModificationDate)">[^<]*</metadata>',b"",t)
        if i.endswith("model_settings.config"): t=re.sub(rb'<metadata key="(source_file|thumbnail_file|thumbnail_no_light_file|top_file|pick_file|gcode_file)"[^>]*/>',b"",t)
        out[re.sub(r"Objects/.*_(\d+)\.model$",r"Objects/\1.model",i)]=t
    return out
def snap(tag):
    p=f"{W}/{tag}.3mf"; s={}
    for n,a in (("objects",dict(detail="full",limit=200)),("plates",{}),("filaments",{})):
        r=call({"objects":"object_list","plates":"plate_list","filaments":"filament_list"}[n],**a)
        if "ERROR" in r and n=="objects": r=call("object_list")
        s[n]=r
    for t in ("printer","process","filament"):
        s["changed "+t]={k:v for k,v in ok(call("settings_get",type=t,compare=":saved",limit=500),t).items()}
    st=call("app_state"); s["project"]=st.get("project"); s["tab"]=st.get("tab") or st.get("active_tab"); s["state"]=st
    r=call("project_export",path=p,format="3mf",overwrite=True,silent=True); s["file"]=members(p) if "ERROR" not in r else r
    return s
DROP={"generation","revision","timestamp","uptime_s","pid","mcp","id","ids","object_id","part_id","instance_id","object_ids","layer_id","slice","sliced","slice_result","thumbnail"}
def clean(v):
    if isinstance(v,dict): return {k:clean(x) for k,x in v.items() if k not in DROP}
    if isinstance(v,list): return [clean(x) for x in v]
    if isinstance(v,float): return round(v,3)
    return v
def diff(a,b,at=""):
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
    old=json.load(open(SRV)); t=time.time(); r=ok(call("app_restart"),"restart"); s=connect(old)
    while [p for p in left() if not p.endswith(".kept")] and time.time()-t<150: time.sleep(.3)
    time.sleep(1); idle(); time.sleep(.5); return time.time()-t
def left(): return [os.path.relpath(p,CONF) for p in glob.glob(CONF+"/open-work/*")]
bad=[]
def check(name,ignore=()):
    idle(); a=snap("a"); took=restart(); b=snap("b"); d=[]
    for k in ("objects","plates","filaments","changed printer","changed process","changed filament","project","tab"): d+=list(diff(clean(a[k]),clean(b[k]),k))
    d+=list(diff(a["file"],b["file"],"file")); d=[x for x in d if not any(re.search(i,x) for i in ignore)]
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
    r=call("object_set_brim_ears",object=2,points=[[8,0],[-8,0]]); print("      ears",str(r)[:140])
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
    print("      painted triangles",{k:sum(t.count(k.encode()) for t in b["file"].values()) for k in("paint_supports","paint_seam","paint_color","paint_fuzzy_skin")})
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
    ok(call("view_set",tab="design") if False else call("tool_call",tool="design_new",args={"discard_changes":True}),"design new"); new()
    def d(t,**a): return ok(call("tool_call",tool=t,args=a),t)
    d("sketch_create",plane="XY"); d("sketch_draw",type="rectangle_2_point",p0=[0,0],p1=[40,25]); d("sketch_finish"); d("solid_extrude",sketch=0,distance=12,operation="new_body"); d("solid_extrude",plane="XY",width=10,height=10,distance=30,operation="new_body")
    print("      placed",str(d("body_place",body=1,move=[50,10,0],rotate={"axis":"z","angle":30}))[:200]); before=d("body_describe"); 
    check("a design that is not on the plate yet"); after=d("body_describe"); x=list(diff(clean(before),clean(after),"bodies")); print(("ok  " if not x else "NOT ")+"  its bodies and where they were placed"); [print("      ",i) for i in x[:6]]; 
    if x: bad.append("design bodies")
    d("design_commit_to_plate",mode="bodies"); idle(); check("a design that is on the plate too"); call("tool_call",tool="design_new",args={"discard_changes":True})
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
        idle(); check("the file "+f)
@case
def printers():
    for p in ("U1 Test","MK4S Test","P3C Test","H3C Test","H2D Test","P2S Desk"): new(p); cube(); sset(wall_loops="5"); check("unsaved on "+p)
@case
def twice(): new(); cube(); sset(wall_loops="5"); idle(); check("once"); check("and once more right after")
@case
def in_the_way():
    new(); cube(); r=call("window_open",key="preferences") if False else call("window_list"); 
    j=call("plate_slice",timeout_s=1); r=call("app_restart"); print(("ok  " if "ERROR" in r else "NOT ")+"while it slices: "+str(r)[:160]); call("app_wait",**{"for":"idle","timeout_s":200})
if __name__=="__main__":
    s=connect(); print(s.get("app",{}) if isinstance(s.get("app"),dict) else "")
    for c in sys.argv[1:] or CASES:
        try: CASES[c]()
        except SystemExit: raise
        except Exception as e: bad.append(c); print("NOT ",c,"broke:",e); traceback.print_exc(limit=2)
    print("bad:",bad)
