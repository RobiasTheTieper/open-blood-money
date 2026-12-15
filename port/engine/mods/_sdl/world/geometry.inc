R"OBM(
-- Preserve shared object handles. Only the handle directory and the
-- appended GLB buffers change. Offsets and handles are 32-bit on every host.
local function blocks(kind)
    local data=resource(kind)
    local tex=kind=="TEX"
    local offset,count=at(data,tex and 4 or 0),at(data,tex and 12 or 4)
    local spans,records={},{}
    local size=offset
    local function add(s)
        local id=count+#records
        -- Reserve the same dynamic handle range as the PC converter.
        assert(id<(tex and 0xa000 or 0x9000),"too many "..kind.." blocks in custom world")
        local bytes=align(s)
        spans[#spans+1]=bytes
        records[#records+1]=pack("<I4I4I4I4",size,#bytes,1,0)
        size=size+#bytes
        return id
    end
    local function finish(handle,relocate)
        local n=count+#records
        local header=tex and pack("<I4I4I4I4",handle,size,size+n*16,n) or pack("<I4I4I4I4",size,n,size,0)
        if tex then
            assert(offset+count*16==#data,"invalid texture handle table")
            return supply(kind,data,header,concat(spans),concat(records))
        end
        local out,last={header},16
        if relocate then
            local edits={}
            -- The PC converter writes a packed tree ID at +0x30 in all
            -- three strip types. Material extensions change the record
            -- length, not that offset. Other handles can be arbitrary data.
            local stripBytes={[0]=72,[1]=144,[6]=96}
            for i=1,count-1 do
                local off,len=unpack("<I4I4",data,offset+i*16+1)
                local base=len>=72 and off+len<=offset and stripBytes[unpack("<I2",data,off+3)]
                if base and (len==(base+15)//16*16 or
                    (len==(base+320+15)//16*16 and data:sub(off+base+1,off+base+4)=="PMFX")) then
                    local id=at(data,off+48)
                    if relocate[id] then edits[#edits+1]=off+48 end
                end
            end
            table.sort(edits)
            for _,off in ipairs(edits) do
                if off>=last then
                    out[#out+1]=data:sub(last+1,off)..word(relocate[at(data,off)])
                    last=off+4
                end
            end
        end
        out[#out+1]=data:sub(last+1,offset)
        out[#out+1]=concat(spans)
        out[#out+1]=data:sub(offset+1,offset+16*count)
        out[#out+1]=concat(records)
        supply(kind,concat(out))
    end
    local function update(id,bytes)
        local k=id-count+1
        local value=align(bytes)
        assert(#value==#spans[k],"asset block changed size")
        spans[k]=value
    end
    if tex then return add,finish,data,offset end
    return add,finish,update
end

local addPrim,finishPrims,updatePrim=blocks("PRM")
local function textures()
    local add,finish,data,offset=blocks("TEX")
    local function block(handle) return at(data,offset+16*handle) end
    local list=block(at(data,0))
    local handles,used={},{}
    for i=1,at(data,list) do
        local id=at(data,list+4*i)
        handles[i]=word(id)
        used[unpack("<I2",data,block(id)+65)]=true
    end
    local nextId,total=1,0
    for _,mat in pairs(materials) do
        while used[nextId] do nextId=nextId+1 end
        assert(nextId<2048,"too many textures")
        mat.id=nextId
        nextId=nextId+1
        local w,h,pixels=8,8,("\255"):rep(256)
        if mat.png then w,h,pixels=image(mat.png) end
        total=total+#pixels
        assert(total<=192*1024*1024,"world texture budget exceeded")
        mat.png=nil
        local pctx="PCTX"..pack("<I4I2I2I4",3,w,h,1)..zeros(16)..word(128)..word(#pixels)..zeros(88)..pixels
        local handle=add(pctx)
        handles[#handles+1]=word(add(pack("<I2I2",w,h)..zeros(16)..pack("c24","world"..mat.id)
            ..word(handle)..word(0)..word(0x50430003)..word(#pctx)..pack("<fI2I2",1,mat.id,0)
            ..word(0x3f700000)..word(0)..word(handle)..word(1)..word(1)..zeros(8)))
    end
    local function copyTexture(rec,pixels,remap)
        while used[nextId] do nextId=nextId+1 end
        assert(nextId<2048,"too many textures")
        local id=nextId
        nextId=nextId+1
        local handle=add(remap(id,pixels))
        rec=replace(replace(rec,44,handle),76,handle)
        rec=rec:sub(1,64)..pack("<I2",id)..rec:sub(67)
        handles[#handles+1]=word(add(rec))
    end
    progress(60)
    importAssets(addPrim,updatePrim,copyTexture)
    finish(add(word(#handles)..concat(handles)))
end
textures()
progress(85)
collectgarbage()


local function packet(values,xyz)
    local prev=values[1]
    local parts={pack("<i4i4i4i4I4I4I4I4",prev[1],prev[2],prev[3],0,0,0,xyz and 0x05000002 or 0,
        0x6d008000 | (#values<<16) | (#values+(xyz and 3 or 4)))}
    for _,v in ipairs(values) do
        parts[#parts+1]=pack("<i2i2i2i2",v[1]-prev[1],v[2]-prev[2],v[3]-prev[3],0)
        prev=v
    end
    return align(concat(parts)..(xyz and "" or "\0"))
end
local function illumination(v,tri,pivot)
    -- Fully baked vertices already include the static lights and sky.
    if v[9] then return {1,1,1} end
    -- A soft sky contribution keeps walls, floors and ceilings legible
    -- even when the mesh has no authored texture or vertex colours.
    local a,b,d=tri[1],tri[2],tri[3]
    local ux,uy,uz=b[1]-a[1],b[2]-a[2],b[3]-a[3]
    local vx,vy,vz=d[1]-a[1],d[2]-a[2],d[3]-a[3]
    local nx,ny,nz=uy*vz-uz*vy,uz*vx-ux*vz,ux*vy-uy*vx
    local norm=math.max(1e-8,math.sqrt(nx*nx+ny*ny+nz*nz))
    local sky=0.46+(0.08*nx+0.16*ny+0.04*nz)/norm
    local c={sky,sky,sky}
    for _,l in ipairs(lamps) do
        local p=l[1]
        local d=(p[1]-v[1]-pivot[1])^2+(p[2]-v[2]-pivot[2])^2+(p[3]-v[3]-pivot[3])^2
        local strength=math.min(1,l[3]*100/(10000+d))
        for i=1,3 do c[i]=c[i]+strength*l[2][i] end
    end
    return c
end
local function shade(v,mat,tri,pivot)
    local c=illumination(v,tri,pivot)
    local function channel(i)
        local diffuse=mat.color[i]*(v[i+5] or 1)
        local light=mat.emission and math.sqrt(diffuse*c[i]*c[i]+mat.emission[i]) or math.sqrt(diffuse)*c[i]
        return math.floor(math.max(0,math.min(255,128*light)))
    end
    return string.char(channel(1),channel(2),channel(3),128)
end
-- Every generated strip contains exactly three vertices. Share the immutable
-- strip lengths across chunks so dense scenery only needs 16 such handles.
local stripCounts={}
local function meshPrim(mesh)
    local vertices,colors,uvs,chunks={},{},{},{}
    local b=mesh.box
    local uvScale=1/2048
    for _,tri in ipairs(mesh) do
        for _,v in ipairs(tri) do
            local value=math.max(math.abs(v[4]),math.abs(v[5]))
            assert(value<1e6,"invalid texture coordinates")
            while value/uvScale>16000 do uvScale=uvScale*2 end
        end
    end
    for j=1,#mesh,16 do
        local xyz,uv,box={},{},bounds()
        local nr=math.min(16,#mesh-j+1)
        for k=j,j+nr-1 do for _,v in ipairs(mesh[k]) do extend(box,v) end end
        local x,y,z,a,d,e=corners(box)
        local scale=math.max(1,a,d,e)/16000
        local function round(n) return math.floor(0.5+n) end
        for k=j,j+nr-1 do
            for _,v in ipairs(mesh[k]) do
                xyz[#xyz+1]={round(v[1]/scale),round(v[2]/scale),round(v[3]/scale)}
                uv[#uv+1]={round(v[4]/uvScale),round(v[5]/uvScale),0}
                colors[#colors+1]=shade(v,mesh.mat,mesh[k],mesh.pivot or origin)
            end
        end
        local pos,tex=packet(xyz,true),packet(uv,false)
        vertices[#vertices+1],uvs[#uvs+1]=pos,tex
        stripCounts[nr]=stripCounts[nr] or addPrim(("\3"):rep(nr))
        chunks[#chunks+1]=pack("<BBBBI4fffff",#pos//16,#tex//16,nr,nr*3,stripCounts[nr],
            scale,x,y,z,math.sqrt(a*a+d*d+e*e))
    end
    local temp=addPrim(pack("<ffffffffffffff",1e38,0,0,0,1e38,0,0,0,b[4],b[5],b[6],b[1],b[2],b[3]))
    if mesh.surface then surface_bind(temp,mesh.surface) end
    local verts,cols,tex,chunk=addPrim(concat(vertices)),addPrim(concat(colors)),addPrim(concat(uvs)),addPrim(concat(chunks))
    local draw=mesh.hidden and 0x800010 or (0x810 | (mesh.mat.draw or 0))
    return addPrim(pack("<BBI2I2I2I4BBI2I4I4I4I2I2",129,0,0,mesh.mat.id,0,0,255,0,0,draw,0xffffffff,temp,#mesh,#mesh*3)
        ..word(verts)..word(cols)..zeros(8)..word(mesh.collision or 0)..word(mesh.solid and 0x72 or 0)
        ..word(tex)..word(chunk)..pack("<BBBBf",0,0,mesh.mat.cutoff or 128,#chunks,uvScale)..(mesh.mat.effects or ""))
end

-- Bounds trees use quantised local coordinates. A leaf is bounded by the
-- mesh batch limit above. Triangle IDs address the sub-strip array in bytes.
local function leaf(items,box)
    local x,y,z,w,h,d=corners(box)
    local scale=16000/math.max(1,w,h,d)
    local center={x,y,z}
    local rows={}
    for i,item in ipairs(items) do
        local q={}
        for k=1,6 do
            q[k]=math.floor(32768+(item[2][k]-center[(k-1)%3+1])*scale)+(k>3 and 1 or 0)
        end
        rows[i]=pack("<I4I2I2I2I2I2I2",item[1],table.unpack(q))
    end
    return word(32)..pack("<ffffI2",x,y,z,scale,#items<<3)..zeros(10)..concat(rows)
end
local function slotBytes(t)
    if not t then return zeros(16) end
    return word(#t)..t:sub(17,20)..t:sub(5,16)..zeros(12)..t
end
local function physics(root,room,lights,remap)
    local oct=resource("OCT")
    local offset,slots=16,{}
    for _,n in ipairs(oldStatic) do
        local group={}
        for j=1,5 do
            local len=at(oct,offset)
            if len>0 then
                group[j]=oct:sub(offset+33,offset+32+len)
                offset=offset+32+len
            else offset=offset+16 end
        end
        slots[n]=group
    end
    slots[root]=slots[library]
    local low,hi=limits[2]-100,limits[5]+200
    local box={limits[1]-50,low,limits[3]-50,limits[4]+50,hi,limits[6]+50}
    local ordered,groups={},{}
    containers(root,ordered)
    for _,n in ipairs(ordered) do
        for j=1,5 do
            local tree
            if n==room then
                local items={}
                -- Moving panels must remain candidates across their travel.
                if j==1 then for _,m in ipairs(meshes) do items[#items+1]={m.node.ref,m.moving and box or m.box} end
                elseif j==2 then for _,l in ipairs(lights) do items[#items+1]={l.ref,box} end end
                if #items>0 then tree=leaf(items,box) end
            else
                local original=slots[n][j]
                if original then
                    local entries={}
                    for atByte=at(original,0),#original-16,16 do
                        local id=remap[at(original,atByte)]
                        if id then entries[#entries+1]=word(id)..original:sub(atByte+5,atByte+16) end
                    end
                    if #entries>0 then
                        assert(#entries<4096,"too many static objects")
                        tree=word(32)..original:sub(5,20)..pack("<I2",#entries<<3)..zeros(10)..concat(entries)
                    end
                end
                if n==root and j==5 then tree=leaf({{room.ref,box}},box) end
            end
            groups[#groups+1]=slotBytes(tree)
        end
    end
    local prefix=oct:sub(1,16)..concat(groups)
    local first,delta,relocate=offset,#prefix-offset,{}
    while at(oct,offset)~=0xffffffff do
        local len=at(oct,offset)
        assert(len>=32 and len<=#oct-offset,"invalid collision record")
        relocate[offset+5]=offset+delta+5
        offset=offset+len
    end
    local strips,trees={},{}
    local stripBase=#oct-offset-4
    local nextTree=offset+delta
    for _,mesh in ipairs(meshes) do
        if mesh.solid then
            mesh.collision=nextTree+5
            local items={}
            for i,tri in ipairs(mesh) do
                local b=bounds()
                for _,v in ipairs(tri) do extend(b,v) end
                items[i]={stripBase,b}
                stripBase=stripBase+8
            end
            local tree=leaf(items,mesh.box)
            trees[#trees+1]=word(#tree+32)..word(0)..tree:sub(5,20)..zeros(8)..tree
            nextTree=nextTree+#tree+32
        end
        local handle=meshPrim(mesh)
        local n=mesh.node
        n.record=n.record:sub(1,12)..word(handle)..n.record:sub(17)
        n.props=common(mesh.pivot or origin,nil,handle).."\6\0\126"
        if mesh.solid then
            for i=0,#mesh-1 do strips[#strips+1]=word((i//16<<24)|(i%16*3<<16)|3)..word(handle) end
        end
    end
    supply("OCT",prefix..oct:sub(first+1,offset)..concat(trees)..oct:sub(offset+1)..concat(strips))
    finishPrims(nil,relocate)
    local x,y,z,w,h,d=corners(box)
    local spatial=leaf({{48,box}},box)..word(1)..identity..pack("<fffffffff",x,y,z,0,0,0,w,h,d)..word(room.ref)..word(0)
    supply("RMI",spatial)
    supply("RMC",spatial)
end
)OBM"
