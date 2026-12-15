R"OBM(
-- Instantiate only named shared resources. No scene root, mission script,
-- briefing, movie, exit sequence or controller is inherited.
local root={name="ROOT",props=library.props,children={},controls={}}
local room=insert(root,node("World",0x100021,0x7200000,
    common(origin)..float(1).."\6\1\6\1\6\0\6\0\6\1"..i32(0).."\7\0"..i32(0)
    ..token("eNormal",14)..token("eUNDEFINED",14)..container(0).."\6\0\6\0"..i32(0)..i32(0)
    ..token("ROOT\\World\\_env_ambient")..array(origin).."\126"))
local parts={}
for i,m in ipairs(meshes) do
    -- Character line tests use NoWalk (0x10) as well as Sight (0x20).
    local name,flags="Mesh"..i,m.solid and 0x200f2 or 0x20082
    if m.moving then
        parts[m.moving]=(parts[m.moving] or 0)+1
        name=(m.pivot and "Leaf_" or "Panel_")..m.moving.."_"..parts[m.moving]
        flags=flags | 0x40000
    end
    m.node=insert(room,node(name,0x200002,flags,""))
end
local lights={}
-- The character shadow uses the strongest downward Sun, or a slanted
-- overhead light in interiors and levels with only local lights.
local function shadowBasis()
    local x,y,z=table.unpack(shadowAxis)
    local h=math.sqrt(x*x+z*z)
    if h<1e-6 then return {0,-1,0, 1,0,0, 0,0,-1} end
    return {x,y,z, -y*x/h,h,-y*z/h, z/h,0,-x/h}
end
for _,directional in ipairs({false,true}) do
    local name=directional and "_env_character" or "_env_ambient"
    local basis=directional and shadowBasis()
    local flags=directional and 0x10080 or 0x80 -- BASEGEOM_CastShadow
    local handle=addPrim(zeros(2).."\12"..zeros(9)..word(3)
        ..(directional and "\141\122\101\255" or "\66\66\66\255")..pack("<f",1)..zeros(4)
        ..(directional and "\136\136\136\255" or zeros(4))
        ..(directional and "\63\55\45\255" or "\40\40\40\255")..zeros(28))
    lights[#lights+1]=insert(room,node(name,0x80000d,flags,common({0,320,0},0,handle,basis)
        .."\6\0"..container(0)..container(0).."\6\1"..(directional and "\6\1\6\1" or "\6\0\6\0")
        .."\6\1"..i32(0)..i32(0)..i32(0)..i32(0).."\126",handle))
end
local level=insert(root,group("Level",origin))
local cast=lookup["root\\m01/m01_characters.zip"]
local function template(name)
    return assert(lookup[(cast.path.."\\"..name):lower()],"unknown object template")
end
local commonObjects=insert(root,group(cast.name,origin))
for _,n in ipairs(cast.children) do
    if n.name:match("^Clothbundles!") or n.name=="AllLevels/equipment.zip" then insert(commonObjects,n)
    elseif n.name=="AllLevels/herosetup_openjacket.zip" then
        insert(commonObjects,n)
        for _,hero in ipairs(n.children) do move(hero,objects.start.pos,objects.start.yaw+180) end
    end
end
for _,ref in ipairs(references) do
    local n=imported[ref.name]
    if n and n~=true then
        insert(commonObjects,n)
        imported[ref.name]=true
    end
end
for _,n in ipairs(library.children) do
    if n.name=="AllLevels/mainsceneincludes.zip" or n.name=="TrackLinkObjects" or n.name=="ZParticleController"
        or (n.name:match("^CloneGroup_") and not n.name:match("^CloneGroup_M01/")) then insert(root,n) end
end
local function box(name,pos,size)
    return node(name,0x2000e1,0x200000,common(pos).."\6\0"..float(size)..float(size)..float(size).."\126")
end
insert(level,box("Interaction",origin,10))
local controller=insert(level,box("Controller",origin,10))
controller.controls={{"ModWorld","\2"..token("").."\126"},{"ScriptC","\2"..token("alllevels\\levelcontrol").."\125\126"}}
local function marker(name,p)
    return insert(level,node(name,0x200002,0x200000,common(p.pos,p.yaw+180).."\6\0\126"))
end
local keys={}
for key in pairs(objects) do keys[#keys+1]=key end
table.sort(keys)
for _,key in ipairs(keys) do
    local o,name=objects[key],key:match("^object_(.+)$")
    if name=="Exit" then
        local exit=insert(level,box(name,o.pos,200))
        exit.controls={{"Action","\2"..token("//alllevels/actions/escape").."\6\1"..token("AT_GENERIC",14)
            ..token("OBMWorldEscape")..token("ROOT\\Level\\Controller")..i32(0)..i32(0).."\6\0"
            ..token("ActionHide")..token("ActionShow")..token("").."\126"}}
        -- Keep the destination visible while the mission gates the Escape action.
        exit.controls[2]={"MapObject","\2"..token("ExitPoint",14).."\6\1\126"}
    elseif name and name:match("^Door_%x+$") and o.extra.door then
        local d=o.extra.door
        assert(d.width>0 and d.width<=10000 and d.height>0 and d.height<=10000,"invalid door dimensions")
        local p={o.pos[1],o.pos[2]+d.height/2,o.pos[3]}
        -- The marker angle describes the width along local +Z. The native
        -- box uses +X for width and +Z for the face normal. If the normal
        -- runs along the door, front and back fittings swing opposite ways.
        o.controller=insert(level,node(name,0x2000e1,0x200000,common(p,d.angle+90).."\6\0"..float(d.width)..float(d.height)..float(12).."\126"))
    elseif name then marker(name,o) end
end
local actorTypes={
    worker="Civilians!Workers!LoadingYardWorkers!LoadingYardWorker_02",
    target_don="Special_characters!DonChilean",target_agent="Special_characters!MovieStarAgent",
    target_son="Special_characters!DonChileanSon",
    guard_patrol="Guards!Hacienda1stFloor!Guard_Patrol_Hallway",
    guard_hallway="Guards!Hacienda1stFloor!Guard_Patrol_Hallway"
}
-- Use only the shared game handlers. The imports follow the Alllevels
-- ScriptC layouts. The level supplies its own routes and assignments.
local roles={civilian=0,guard=1,vip=2,target=3,police=5,optional_target=6}
local function actorController(role)
    local function int(v) return "\1"..word(1)..i32(v).."\124" end
    local base=int(1)..int(0)..int(assert(roles[role],"unknown actor role"))..token("")
    local security=role=="guard" or role=="police"
    local human=int(security and 2 or 0)..int(0)..int(security and 0 or 1)
    -- Armed shares Civilian's idle dispatcher and reacts to crime without
    -- Guard's campaign-specific quarters controller. Its three extra
    -- imports are the initial item reference, armed response and profile.
    local script=security and "alllevels\\armed" or "alllevels\\civilian"
    local extra=""
    if security then
        local item=template("AllLevels/equipment.zip\\AllLevels/weapons.zip\\Weapons\\Guns\\Gun_HKusp_01")
        extra=token(item.path)..int(1)..int(0)
    end
    return {"ScriptC","\2"..token(script)..base..human..extra.."\125\126"}
end
local function actor(name,p)
    local kind=p.extra.type or "worker"
    local src=template("Characters!"..assert(actorTypes[kind],"unknown actor type "..kind))
    local a=insert(level,modelNode(src,name))
    move(a,p.pos,p.yaw+180)
    local ground=insert(a,modelNode(src.children[1],"Ground",0x10000)) -- BASEGEOM_CastShadow
    move(ground,origin)
    if p.extra.appearance then appearance(ground,p.extra.appearance) end
    if p.extra.role then ground.controls={actorController(p.extra.role)} end
end
for _,key in ipairs(keys) do
    local name=key:match("^actor_(.+)$")
    if name then actor(name,objects[key]) end
end

local remap={[1]=1}
assign(root,false)
local names={}
local function visit(n,path)
    if n.source then remap[n.source]=n.ref end
    if n.type==0x100021 then names[#names+1]=path.."\0"..word(#names) end
    for _,c in ipairs(n.children) do visit(c,path=="" and c.name or path.."\\"..c.name) end
end
visit(root,"")
supply("SGP",zeros(8)..word(#names)..zeros(8+#names*12)..concat(names))
progress(90)
physics(root,room,lights,remap)
progress(95)
serialize(root,navigation(keys))
)OBM"
