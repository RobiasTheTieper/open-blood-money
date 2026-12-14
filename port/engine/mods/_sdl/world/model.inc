R"OBM(
-- glTF indices start at zero. Keep buffer accesses inside their view,
-- including the last interleaved element.
local function bounds()
    return {math.huge,math.huge,math.huge,-math.huge,-math.huge,-math.huge}
end
local function extend(b,p)
    for i=1,3 do
        assert(math.abs(p[i])<1000000,"invalid world coordinate")
        b[i]=math.min(b[i],p[i])
        b[i+3]=math.max(b[i+3],p[i])
    end
end
local function corners(b)
    local x,y,z=(b[1]+b[4])/2,(b[2]+b[5])/2,(b[3]+b[6])/2
    return x,y,z,b[4]-x,b[5]-y,b[6]-z
end
local installedMaterials={}
local function moverId(id)
    if id then assert(type(id)=="string" and id:match("^%x+$") and #id==32,"invalid moving panel") end
    return id
end
local objects,meshes,walk,materials,limits,lamps={},{},{},{},bounds(),{}
local references={}
local function loadModel(path)
    local g,bin=model(path)
    references=(g.extras or {}).obm_assets or {}
    local function view(index)
        local b=g.bufferViews[index+1]
        local off=b.byteOffset or 0
        assert(b.buffer==0 and off>=0 and b.byteLength>0 and off+b.byteLength<=#bin,"invalid buffer view")
        return off,b.byteLength,b.byteStride
    end
    local function accessor(index,kind)
        local a=g.accessors[index+1]
        local off,len,stride=view(a.bufferView)
        local fmt=kind=="SCALAR" and ({[5121]="B",[5123]="I2",[5125]="I4"})[a.componentType]
        if a.componentType==5126 and kind~="SCALAR" then fmt=kind=="VEC3" and "fff" or "ff" end
        assert(fmt and a.type==kind and not a.sparse,"unsupported GLB accessor")
        local size,base=string.packsize(fmt),a.byteOffset or 0
        stride=stride or size
        assert(stride>=size and stride<=252 and a.count>0 and a.count<=600000 and base>=0
            and base+(a.count-1)*stride+size<=len,"accessor outside view")
        return function(i)
            assert(i>=0 and i<a.count,"invalid vertex index")
            return unpack("<"..fmt,bin,off+base+stride*i+1)
        end,a.count
    end
    local function matrix(n,parent)
        local t,q,s=n.translation or origin,n.rotation or {0,0,0,1},n.scale or {1,1,1}
        local a,b,c,d=table.unpack(q)
        local m=n.matrix or {
            (1-2*(b*b+c*c))*s[1],2*(a*b+c*d)*s[1],2*(a*c-b*d)*s[1],0,
            2*(a*b-c*d)*s[2],(1-2*(a*a+c*c))*s[2],2*(b*c+a*d)*s[2],0,
            2*(a*c+b*d)*s[3],2*(b*c-a*d)*s[3],(1-2*(a*a+b*b))*s[3],0,t[1],t[2],t[3],1}
        return function(x,y,z)
            return parent(x*m[1]+y*m[5]+z*m[9]+m[13],x*m[2]+y*m[6]+z*m[10]+m[14],x*m[3]+y*m[7]+z*m[11]+m[15])
        end
    end
    local seen,total={},0
    local function visit(index,parent,depth)
        assert(depth<64 and not seen[index],"invalid node hierarchy")
        seen[index]=true
        local n=g.nodes[index+1]
        local point=matrix(n,parent)
        local name=n.name or ("mesh"..index)
        local pos=point(0,0,0)
        local front=point(0,0,-1)
        local yaw=math.deg(math.atan(front[1]-pos[1],front[3]-pos[3]))
        local extra=n.extras or {}
        if name=="start" or name:match("^object_") or name:match("^actor_") then
            assert(name:match("^[%w_%.%- ]+$") and #name<=60 and not objects[name],"invalid or duplicate marker")
            objects[name]={pos=pos,yaw=extra.yaw or yaw,extra=extra}
            extend(limits,pos)
        elseif n.extensions and n.extensions.KHR_lights_punctual then
            local light=g.extensions.KHR_lights_punctual.lights[n.extensions.KHR_lights_punctual.light+1]
            if light.type=="point" and #lamps<64 then
                lamps[#lamps+1]={pos,light.color or {1,1,1},light.intensity or 1}
            end
        elseif n.mesh and name:match("^room_") then
            local b=bounds()
            for _,p in ipairs(g.meshes[n.mesh+1].primitives) do
                local xyz,count=accessor(p.attributes.POSITION,"VEC3")
                total=total+count
                assert(total<=600000,"room mesh budget exceeded")
                for i=0,count-1 do extend(b,point(xyz(i))) end
            end
            zone(name:sub(6),table.unpack(b))
        elseif n.mesh and not name:match("^portal_") then
            local nav=name:match("^nav_")
            local moving=moverId(extra.obm_mover)
            for _,p in ipairs(g.meshes[n.mesh+1].primitives) do
                assert((p.mode or 4)==4,"expected triangle mesh")
                local xyz,count=accessor(p.attributes.POSITION,"VEC3")
                local uv=p.attributes.TEXCOORD_0 and accessor(p.attributes.TEXCOORD_0,"VEC2")
                local idx=function(i) return i end
                if p.indices then idx,count=accessor(p.indices,"SCALAR") end
                total=total+count
                assert(count%3==0 and total<=600000,"invalid triangle count")
                local key=(p.material or -1)+1
                local mat=materials[key] or installedMaterials[key]
                if not mat then
                    local pbr=key>0 and g.materials[key].pbrMetallicRoughness or {}
                    mat={color=pbr.baseColorFactor or {1,1,1,1}}
                    local extra=key>0 and g.materials[key].extras or {}
                    if extra.obm_texture_source then
                        local id=extra.obm_texture_id
                        assert(type(id)=="number" and id%1==0 and id>0 and id<65536,"invalid installed texture")
                        mat.source=extra.obm_texture_source
                        mat.texture=id
                        installedMaterials[key]=mat
                    elseif pbr.baseColorTexture then
                        local img=g.images[g.textures[pbr.baseColorTexture.index+1].source+1]
                        local off,len=view(img.bufferView)
                        mat.png=bin:sub(off+1,off+len)
                    end
                    if not installedMaterials[key] then materials[key]=mat end
                end
                local function vertex(i)
                    local j=idx(i)
                    local v=point(xyz(j))
                    if uv then v[4],v[5]=uv(j) else v[4],v[5]=0,0 end
                    extend(limits,v)
                    return v
                end
                for i=0,count-1,3 do
                    local tri={vertex(i),vertex(i+2),vertex(i+1)}
                    if nav then walk[#walk+1]=tri
                    else
                        local mesh=meshes[#meshes]
                        local solid=extra.collide~=false and not name:match("^nocol_")
                        local hidden=name:match("^col_")~=nil
                        if not mesh or mesh.moving~=moving or mesh.mat~=mat or mesh.solid~=solid or mesh.hidden~=hidden or #mesh>=192 then
                            mesh={mat=mat,solid=solid,hidden=hidden,box=bounds(),moving=moving}
                            meshes[#meshes+1]=mesh
                        end
                        for _,v in ipairs(tri) do extend(mesh.box,v) end
                        mesh[#mesh+1]=tri
                    end
                end
            end
        end
        for _,id in ipairs(n.children or {}) do visit(id,point,depth+1) end
    end
    for _,id in ipairs(g.scenes[(g.scene or 0)+1].nodes) do
        visit(id,function(x,y,z) return {100*x,100*y,-100*z} end,0)
    end
    assert(objects.start and #meshes>0 and #meshes<2048,"world needs geometry and a start marker")
end
loadModel(...)

)OBM"
