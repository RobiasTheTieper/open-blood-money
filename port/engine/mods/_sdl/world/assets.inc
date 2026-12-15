R"OBM(
-- Resolve references against the local installation. Geometry numbers are
-- scoped to one archive. Verify both the type and the name before importing.
local imported={}
local function replace(s,k,v)
    return s:sub(1,k)..word(v)..s:sub(k+5)
end
local function appearance(n,ref)
    n.record=replace(n.record,12,ref.handle)
    n.props=replace(replace(n.props,81,ref.handle),88,ref.variant)
end

local function directory(data,tex)
    local offset,count=at(data,tex and 4 or 0),at(data,tex and 12 or 4)
    return function(id)
        assert(id>0 and id<count,"invalid installed asset handle "..id)
        local pos,size=unpack("<I4I4",data,offset+16*id+1)
        assert(pos+size<=offset,"invalid installed asset span")
        return data:sub(pos+1,pos+size)
    end
end
local function texturesFrom(code,copy)
    if code=="M01" then return function(id) return id end end
    local tex=resource("TEX",code)
    local read=directory(tex,true)
    local list=read(at(tex,0))
    local entries,ids={},{}
    for i=1,at(list,0) do
        local rec=read(at(list,4*i))
        entries[unpack("<I2",rec,65)]=rec
    end
    local function mapped(id)
        if not entries[id] then return 0 end
        if not ids[id] then
            local rec=entries[id]
            copy(rec,read(at(rec,44)),function(value,pixels)
                ids[id]=value
                local faces=at(pixels,28)
                if pixels:sub(1,4)=="PCTX" and faces~=0 then
                    for k=faces,faces+20,4 do pixels=replace(pixels,k,mapped(at(pixels,k))) end
                end
                return pixels
            end)
        end
        return ids[id]
    end
    return mapped
end

-- SPcMaterialExtension also names textures independently of the diffuse map.
local function effects(r,kind,texture)
    local k=kind==1 and 144 or kind==6 and 96 or 72
    if r:sub(k+1,k+4)~="PMFX" then return "" end
    local fx=r:sub(k+1,k+320)
    for _,p in ipairs({8,10,12,14,16,18,20,22,140,228,230,232,234,236}) do
        local id=unpack("<I2",fx,p+1)
        if id~=0 then fx=fx:sub(1,p)..pack("<I2",texture(id))..fx:sub(p+3) end
    end
    return fx
end

-- Remap the reachable mesh blocks only. Rig variants can refer back to the
-- owning primitive, so reserve the destination before following any links.
local function primitivesFrom(code,read,texture,add,update,selected)
    if code=="M01" then return function(h) return h end end
    local mapped={[0]=0}
    local function relocate(h,edit)
        if mapped[h] then return mapped[h] end
        local bytes=read(h)
        local id=add(bytes)
        mapped[h]=id
        if edit then update(id,edit(bytes)) end
        return id
    end
    local function link(s,k,edit)
        return replace(s,k,relocate(at(s,k),edit))
    end
    local function material(s,k)
        local t=unpack("<I2",s,k+1)
        if t==0 or t==65535 then return s end
        return s:sub(1,k)..pack("<I2",texture(t))..s:sub(k+3)
    end
    -- A single rig can contain hundreds of parts for unrelated costumes.
    -- Keep its header, the selected variants and their linked parts.
    local skip,arrays={},{}
    for h,wanted in pairs(selected) do
        local root=read(h)
        if unpack("<I2",root,3)==1 and at(root,120)~=0 and not wanted[0] then
            local arrayId=at(root,120)
            local array=read(arrayId)
            local keep={[h]=true}
            for id in pairs(wanted) do
                assert(id<root:byte(77) and at(array,id*8)>0,"unavailable costume variant "..id)
                local list=read(at(array,id*8+4))
                for i=0,at(array,id*8)-1 do keep[at(list,32*i+28)]=true end
            end
            arrays[arrayId]=wanted
            local p=at(root,8)
            while p~=0 do
                local nextPart=at(read(p),8)
                if not keep[p] then skip[p]=nextPart end
                p=nextPart
            end
        end
    end
    local primitive
    local function setup(r)
        local function header(bytes)
            if #bytes==80 then return link(bytes,72) end -- rig constraints
            return bytes
        end
        local nextPart=at(r,8)
        while skip[nextPart] do nextPart=skip[nextPart] end
        r=replace(r,8,nextPart)
        return link(link(material(r,4),24,header),8,primitive)
    end
    local function variants(array,count,wanted)
        for i=0,count-1 do
            if wanted and not wanted[i] then array=replace(replace(array,8*i,0),8*i+4,0) end
            local n=at(array,8*i)
            array=link(array,8*i+4,function(list)
                local parts={}
                for j=0,n-1 do
                    local v=list:sub(32*j+1,32*j+32)
                    parts[j+1]=link(setup(v),28,primitive)
                end
                return concat(parts)..list:sub(n*32+1)
            end)
        end
        return array
    end
    primitive=function(r)
        local kind=unpack("<I2",r,3)
        assert(kind==0 or kind==1 or kind==6,"unsupported installed model type "..kind)
        r=setup(r)
        for _,k in ipairs({32,40,44,56}) do r=link(r,k) end
        local colors=at(r,36)
        r=replace(r,36,(colors&0x80000000)|relocate(colors&0x7fffffff))
        r=replace(r,48,0) -- collision indices belong to the source octree
        r=link(r,60,function(chunks)
            for i=0,r:byte(68)-1 do chunks=link(chunks,i*(kind==1 and 36 or 28)+4) end
            return chunks
        end)
        if kind==1 then
            for k=80,140,4 do
                if k==120 then r=link(r,k,function(array) return variants(array,r:byte(77),arrays[at(r,k)]) end)
                elseif k==136 then
                    r=link(r,k,function(poses) return link(link(link(poses,0),4),12) end)
                else r=link(r,k) end
            end
        elseif kind==6 then
            r=material(material(link(link(r,72),76),92),94)
        end
        local fx=effects(r,kind,texture)
        if #fx>0 then
            local offset=kind==1 and 144 or kind==6 and 96 or 72
            r=r:sub(1,offset)..fx..r:sub(offset+321)
        end
        return r
    end
    return function(h) return relocate(h,primitive) end
end

-- Static placements use the same local bottom-centre pivot as the Blender
-- preview. Rebuild triangles so the new world's lighting and collision apply.
local function stream(data,offset,count)
    local x,y,z=unpack("<i4i4i4",data,offset+1)
    local format=data:byte(offset+32)==0x6e and "<bbbb" or "<i2i2i2i2"
    local result,p={},offset+33
    for i=1,count do
        local a,b,c,unused
        a,b,c,unused,p=unpack(format,data,p)
        x,y,z=x+a,y+b,z+c
        result[i]={x,y,z}
    end
    return result
end
local function prop(ref,h,read,texture)
    local box,parts,seen=bounds(),{},{}
    while h~=0 do
        assert(not seen[h],"cyclic model")
        seen[h]=true
        local r=read(h)
        h=at(r,8)
        local kind,id=unpack("<I2I2",r,3)
        if (kind==0 or kind==6) and at(r,16)&0x800000==0 and at(r,60)~=0 then
            local mat={id=texture(id),color={1,1,1,1},draw=at(r,16)&0x4e303,cutoff=r:byte(67)}
            if kind==0 then mat.effects=effects(r,kind,texture) end
            local part={mat=mat}
            parts[#parts+1]=part
            local xyz=read(at(r,32))
            local uv=at(r,56)~=0 and read(at(r,56))
            local chunks=read(at(r,60))
            local scaleUV=unpack("<f",r,69)
            local strips=unpack("<I2",r,29)
            local a,b=0,0
            for i=0,r:byte(68)-1 do
                local dx,du,ns,n,lengths,scale=unpack("<BBBBI4f",chunks,28*i+1)
                local points=stream(xyz,a,n)
                local coords=uv and stream(uv,b,n)
                a,b=a+dx*16,b+du*16
                for j,v in ipairs(points) do
                    for k=1,3 do v[k]=v[k]*scale end
                    v[4],v[5]=coords and coords[j][1]*scaleUV or 0,coords and coords[j][2]*scaleUV or 0
                    extend(box,v)
                end
                local sizes,base=read(lengths),1
                for j=1,ns do
                    if kind==0 and strips<=0 then break end
                    strips=strips-1
                    local size=sizes:byte(j)
                    for k=0,size-3 do
                        local v=base+k
                        local swap=k%2
                        part[#part+1]={points[v],points[v+2-swap],points[v+1+swap]}
                    end
                    base=base+size
                end
            end
        end
    end
    local x,y,z=(box[1]+box[4])/2,box[2],(box[3]+box[6])/2
    local m=ref.matrix
    local function point(v)
        local function row(r)
            return r[1]*(v[1]-x)+r[2]*(v[3]-z)+r[3]*(v[2]-y)+r[4]*100
        end
        local p={row(m[1]),row(m[3]),row(m[2]),v[4],v[5]}
        extend(limits,p)
        return p
    end
    local count=#meshes
    for _,part in ipairs(parts) do
        local mesh
        for _,t in ipairs(part) do
            if not mesh or #mesh>=192 then
                assert(#meshes<2047,"too many world mesh batches")
                mesh={mat=part.mat,moving=moverId(ref.mover),solid=ref.solid~=false,hidden=false,box=bounds()}
                meshes[#meshes+1]=mesh
            end
            local tri={point(t[1]),point(t[2]),point(t[3])}
            for _,p in ipairs(tri) do extend(mesh.box,p) end
            mesh[#mesh+1]=tri
        end
    end
    assert(#meshes>count,"no visible geometry for "..ref.name)
end

local function importBank(code,refs,add,update,texture)
    local numbers,dict=byNumber,strings
    if code~="M01" then
        local _,unused
        _,unused,numbers,dict=readLibrary(resource("GMS",code),resource("BUF",code),resource("PRP",code))
    end
    local read=directory(resource("PRM",code),false)
    local selected={}
    local function selectVariant(n)
        local h=at(n.record,12)
        if h~=0 and n.props:byte(88)==9 then
            selected[h]=selected[h] or {}
            selected[h][at(n.props,88)]=true
        end
    end
    for _,ref in ipairs(refs) do
        local n=numbers[ref.geom]
        if n and n.type==0x2003e9 then selectVariant(n)
        elseif n and n.type==0x100446 then
            for _,c in ipairs(n.children) do if c.name=="Ground" then selectVariant(c) end end
        end
    end
    local prim=primitivesFrom(code,read,texture,add,update,selected)
    local function model(n)
        assert(n.props:byte(88)==9,"unsupported appearance "..n.name)
        local h=at(n.record,12)
        assert(h~=0 and unpack("<I2",read(h),3)==1,"expected a character rig for "..n.name)
        return {handle=prim(h),variant=at(n.props,88)}
    end
    for _,ref in ipairs(refs) do
        local n=numbers[ref.geom]
        local message="missing "..ref.kind.." "..code.." / "..ref.name.." #"..ref.geom
        assert(n,message)
        if ref.kind=="actor" then
            assert(n.type==0x2003e9 and n.path:find("\\"..ref.name.."\\",1,true),message)
            local m=model(n)
            ref.handle,ref.variant=m.handle,m.variant
        elseif ref.kind=="prop" then
            assert(n.type==0x200002 and n.name==ref.name,message)
            prop(ref,at(n.record,12),read,texture)
        elseif not imported[ref.name] then
            assert(n.name==ref.name,message)
            if ref.kind=="outfit" then
                assert(n.type==0x100446,message)
                local src=lookup["root\\m01/m01_characters.zip\\clothbundles!hmas_chileanguard_01"]
                local outfit=modelNode(src,n.name)
                local ground=insert(outfit,modelNode(src.children[1],"Ground"))
                local source
                for _,c in ipairs(n.children) do if c.name=="Ground" then source=c end end
                appearance(ground,model(assert(source,message)))
                imported[n.name]=outfit
            else
                assert(ref.kind=="pickup" and n.type==0x100428,message)
                -- Re-intern the item enums. The source mission's animation
                -- offsets and controllers cannot be used in a custom world.
                local p=n.props
                assert(p:byte(95)==14 and p:byte(100)==14,message)
                local item=node(n.name,n.type,n.flags,common(origin)..p:sub(86,94)
                    ..token(dict[at(p,95)+1],14)..token(dict[at(p,100)+1],14)
                    .."\6\0"..i32(0).."\6\1"..token("")..token("")..token("").."\7\1\6\1\6\1\126")
                for _,c in ipairs(n.children) do
                    if c.type==0x200006 or c.type==0x200002 then
                        local h=prim(at(c.record,12))
                        local props="\2"..token("BOUNDING_Static",14)..c.props:sub(7,80)..i32(h).."\6\0"
                        if c.type==0x200006 then props=props..i32(at(c.props,88))..i32(0)..token("") end
                        insert(item,node(c.name,c.type,c.flags,props.."\126",h))
                    end
                end
                imported[n.name]=item
            end
        end
    end
end
local function importAssets(add,update,copyTexture)
    local groups,codes={},{}
    local function queue(ref)
        local code=ref.mission
        if not groups[code] then
            groups[code]={}
            codes[#codes+1]=code
        end
        table.insert(groups[code],ref)
    end
    if #references>0 then
        for _,n in pairs(lookup) do
            if (n.type==0x100428 and n.path:lower():find("alllevels/equipment.zip",1,true))
                or (n.type==0x100446 and n.name:match("^Clothbundles!")) then imported[n.name]=true end
        end
    end
    assert(#references<=4096,"too many asset placements")
    for _,ref in ipairs(references) do
        assert(ref.kind=="prop" or ref.kind=="outfit" or ref.kind=="pickup","unknown object reference")
        queue(ref)
    end
    for _,o in pairs(objects) do
        if o.extra.appearance then
            assert(o.extra.appearance.kind=="actor","invalid actor reference")
            queue(o.extra.appearance)
        end
    end
    local bySource={}
    for _,mat in pairs(installedMaterials) do
        local code=mat.source
        if not bySource[code] then
            if not groups[code] then codes[#codes+1]=code end
            bySource[code]={}
        end
        table.insert(bySource[code],mat)
    end
    table.sort(codes)
    for i,code in ipairs(codes) do
        local texture=texturesFrom(code,copyTexture)
        for _,mat in ipairs(bySource[code] or {}) do
            mat.id=texture(mat.texture)
            assert(mat.id~=0 and mat.id<2048,"missing installed texture")
        end
        if groups[code] then importBank(code,groups[code],add,update,texture) end
        progress(60+25*i/#codes)
        collectgarbage()
    end
end
)OBM"
