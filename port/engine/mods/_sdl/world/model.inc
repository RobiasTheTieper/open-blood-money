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
local shadowAxis={.48,-.8,.36}
local references={}
local function loadModel(path)
    progress(5)
    -- Room bounds and triangle corners share the same world budget.
    local g,bin=model(path)
    local detailed=(g.extras or {}).obm_surfaces==1
    local maxCorners=(detailed and 4000000 or 600000)*3
    local legacyCorners=0
    local decoration={}
    local sunIntensity=0
    references=(g.extras or {}).obm_assets or {}
    local function sameTexture(base,glow)
        if not base or not glow then return not base and not glow end
        if (base.texCoord or 0)~=0 or (glow.texCoord or 0)~=0 then return false end
        -- Blender can emit separate texture entries for two sockets on
        -- the same image node. Both can use our single texture stage.
        local a,b=g.textures[base.index+1],g.textures[glow.index+1]
        return a and b and a.source==b.source and a.sampler==b.sampler
    end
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
        local scale=1
        if kind=="COLOR" then
            kind=a.type
            assert(kind=="VEC3" or kind=="VEC4","invalid vertex color")
            local unit=({[5121]="B",[5123]="I2",[5126]="f"})[a.componentType]
            assert(unit and (unit=="f" or a.normalized),"unsupported vertex color")
            fmt=unit:rep(kind=="VEC3" and 3 or 4)
            scale=unit=="B" and 1/255 or unit=="I2" and 1/65535 or 1
        elseif a.componentType==5126 and kind~="SCALAR" then fmt=kind=="VEC3" and "fff" or "ff" end
        assert(fmt and a.type==kind and not a.sparse,"unsupported GLB accessor")
        local size,base=string.packsize(fmt),a.byteOffset or 0
        stride=stride or size
        assert(stride>=size and stride<=252 and a.count>0 and a.count<=maxCorners and base>=0
            and base+(a.count-1)*stride+size<=len,"accessor outside view")
        return function(i)
            assert(i>=0 and i<a.count,"invalid vertex index")
            return unpack("<"..fmt,bin,off+base+stride*i+1)
        end,a.count,scale,{off+base,stride,({[5121]=1,[5123]=2,[5125]=4,[5126]=4})[a.componentType]}
    end
    -- Queue indexed primitives until every door marker is known. All streams
    -- are validated by accessor() before the native reader sees a byte offset.
    local queue,groups,images={},{},{}
    local white={color={1,1,1,1}}
    local function imageId(tex,lightmap)
        if not tex then return 0 end
        assert(lightmap or (tex.texCoord or 0)==0,"world surfaces require UV0")
        local img=g.images[g.textures[tex.index+1].source+1]
        local key=img.bufferView
        if not images[key] then
            local off,len=view(key)
            images[key]=surface_image(bin:sub(off+1,off+len))
        end
        return images[key]
    end
    local function queueSurface(p,source,key,moving,point,nv,ni,baked,atlas)
        local lightmap=imageId(atlas,true)
        local id=key..":"..(moving or "")..(baked and ":lit" or ":plain")..":"..lightmap
        local group=groups[id]
        if not group then
            local pbr=source.pbrMetallicRoughness or {}
            local ext=source.extensions or {}
            local coat=ext.KHR_materials_clearcoat or {}
            local albedo=pbr.baseColorFactor or {1,1,1}
            local glow=source.emissiveFactor or origin
            local strength=(ext.KHR_materials_emissive_strength or {}).emissiveStrength or 1
            local normal=source.normalTexture
            local maps={imageId(pbr.baseColorTexture),imageId(normal),imageId(pbr.metallicRoughnessTexture),lightmap}
            local props={pbr.metallicFactor or 1,pbr.roughnessFactor or 1,coat.clearcoatFactor or 0,coat.clearcoatRoughnessFactor or 0,
                normal and (normal.scale or 1) or 0,100*((source.extras or {}).obm_height or 0),baked and 1 or 0,0,
                albedo[1],albedo[2],albedo[3],1,glow[1]*strength,glow[2]*strength,glow[3]*strength,0}
            group={maps=maps,props=props,moving=moving,nv=0,ni=0}
            groups[id]=group
            queue[#queue+1]=group
        end
        local function stream(index,kind,count)
            if not index then return end
            local _,size,_,desc=accessor(index,kind)
            assert(size==count,"mismatched surface attributes")
            return desc
        end
        local a=p.attributes
        local m={}
        local pos=point(0,0,0)
        for k=1,3 do
            local v=point(k==1 and 1 or 0,k==2 and 1 or 0,k==3 and 1 or 0)
            for i=1,3 do m[#m+1]=v[i]-pos[i] end
        end
        group[#group+1]={m=m,pos=pos,nv=nv,ni=ni,xyz=stream(a.POSITION,"VEC3",nv),normal=stream(a.NORMAL,"VEC3",nv),
            lightUV=atlas and stream(a["TEXCOORD_"..atlas.texCoord],"VEC2",nv),
            uv=stream(a.TEXCOORD_0,"VEC2",nv),color=stream(a.COLOR_0,"COLOR",nv),index=stream(p.indices,"SCALAR",ni)}
        group.nv,group.ni=group.nv+nv,group.ni+ni
    end
    local function emitSurface(group,part,plane)
        local maps=group.maps
        local id=surface_begin(group.nv,group.ni,maps[1],maps[2],maps[3],maps[4],group.props)
        local pivot=part.pivot or origin
        for _,p in ipairs(group) do
            for i=1,3 do p.m[9+i]=p.pos[i]-pivot[i] end
            surface_append(bin,p.nv,p.ni,p.xyz,p.normal,p.uv,p.color,p.index,p.m,plane,p.lightUV)
        end
        local box={surface_finish()}
        if #box==0 then return end
        local lo,hi={},{}
        for i=1,3 do lo[i],hi[i]=box[i]+pivot[i],box[i+3]+pivot[i] end
        extend(limits,lo)
        extend(limits,hi)
        part.box,part.surface=box,id
        -- A single bounds proxy gives the existing visibility and scene
        -- controllers a regular primitive. It never enters the collision tree.
        part[1]={{box[1],box[2],box[3],0,0},{box[4],box[5],box[6],0,0},{box[1],box[5],box[6],0,0}}
        return part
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
            elseif light.type=="directional" and (light.intensity or 1)>sunIntensity then
                -- glTF lights face local -Z. ProcessEnvironment divides by
                -- the vertical component when finding floor receivers.
                local x,y,z=front[1]-pos[1],front[2]-pos[2],front[3]-pos[3]
                local length=math.sqrt(x*x+y*y+z*z)
                if y < -.1*length then
                    shadowAxis={x/length,y/length,z/length}
                    sunIntensity=light.intensity or 1
                end
            end
        elseif n.mesh and name:match("^room_") then
            local b=bounds()
            for _,p in ipairs(g.meshes[n.mesh+1].primitives) do
                local xyz,count=accessor(p.attributes.POSITION,"VEC3")
                total=total+count
                assert(total<=maxCorners,"room mesh budget exceeded")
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
                local color,scale
                if p.attributes.COLOR_0 then
                    local colors
                    color,colors,scale=accessor(p.attributes.COLOR_0,"COLOR")
                    assert(colors==count,"mismatched vertex colors")
                end
                local idx=function(i) return i end
                local positions=count
                if p.indices then idx,count=accessor(p.indices,"SCALAR") end
                total=total+count
                assert(count%3==0,"invalid triangle count")
                assert(total<=maxCorners,"world geometry budget exceeded")
                local key=(p.material or -1)+1
                local source=key>0 and g.materials[key] or {}
                local solid=extra.collide~=false and not name:match("^nocol_")
                local hidden=name:match("^col_")~=nil
                if detailed and extra.obm_surface and not nav and not hidden and not (source.extras or {}).obm_texture_source then
                    queueSurface(p,source,key,moving,point,positions,count,color and extra.obm_baked_light==true,extra.obm_lightmap)
                    if not solid then goto nextPrimitive end
                    hidden=true
                end
                legacyCorners=legacyCorners+count
                assert(legacyCorners<=600000*3,"world collision and legacy geometry budget exceeded")
                if detailed and hidden then key=-1; materials[key]=white end
                local mat=materials[key] or installedMaterials[key]
                if not mat then
                    local source=key>0 and g.materials[key] or {}
                    local pbr=source.pbrMetallicRoughness or {}
                    mat={color=pbr.baseColorFactor or {1,1,1,1}}
                    -- A single texture stage can also light itself when the
                    -- emitter uses the same image and UVs as the base colour.
                    local base,glow=pbr.baseColorTexture,source.emissiveTexture
                    local emission=source.emissiveFactor
                    if emission and sameTexture(base,glow) then
                        local ext=source.extensions and source.extensions.KHR_materials_emissive_strength
                        local strength=ext and ext.emissiveStrength or 1
                        mat.emission={}
                        for k=1,3 do mat.emission[k]=math.max(0,emission[k]*strength) end
                    end
                    local extra=source.extras or {}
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
                -- Dense indexed scenery can reuse transformed vertices. Door
                -- leaves need private copies when rebased to their hinges.
                local cache=not moving and count>positions and {}
                local function vertex(i)
                    local j=idx(i)
                    if cache and cache[j] then return cache[j] end
                    local v=point(xyz(j))
                    if uv then v[4],v[5]=uv(j) else v[4],v[5]=0,0 end
                    if color then
                        local r,g,b=color(j)
                        assert(r>=0 and g>=0 and b>=0 and r*scale<=1 and g*scale<=1 and b*scale<=1,"invalid vertex color")
                        v[6],v[7],v[8]=r*scale,g*scale,b*scale
                        if extra.obm_baked_light==true then v[9]=true end
                    end
                    extend(limits,v)
                    if cache then cache[j]=v end
                    return v
                end
                for i=0,count-1,3 do
                    local tri={vertex(i),vertex(i+2),vertex(i+1)}
                    if nav then walk[#walk+1]=tri
                    else
                        -- Keep editable Blender props separate on disk. Static
                        -- decoration with a shared material can draw together.
                        local batch=not solid and not hidden and not moving
                        local mesh=batch and decoration[mat] or meshes[#meshes]
                        -- Each primitive consumes six PRM handles. Use the full
                        -- uint8 chunk count for non-colliding static scenery.
                        -- Keep collision leaves and moving parts small.
                        local capacity=solid and 192 or (batch and 255*16 or 768)
                        if not mesh or mesh.moving~=moving or mesh.mat~=mat or mesh.solid~=solid or mesh.hidden~=hidden or #mesh>=capacity then
                            mesh={mat=mat,solid=solid,hidden=hidden,box=bounds(),moving=moving}
                            meshes[#meshes+1]=mesh
                            if batch then decoration[mat]=mesh end
                        end
                        for _,v in ipairs(tri) do extend(mesh.box,v) end
                        mesh[#mesh+1]=tri
                    end
                end
                ::nextPrimitive::
            end
        end
        for _,id in ipairs(n.children or {}) do visit(id,point,depth+1) end
    end
    local roots=g.scenes[(g.scene or 0)+1].nodes
    for i,id in ipairs(roots) do
        visit(id,function(x,y,z) return {100*x,100*y,-100*z} end,0)
        progress(10+40*i/#roots)
    end
    -- The single-door controller rotates each part around its own origin.
    -- Rebase both draw and collision vertices to the jamb after reading all
    -- markers (the exporter can put the marker after its mesh).
    local function leaf(mesh,door,axis,side)
        local pivot={}
        for i=1,3 do pivot[i]=door.pos[i]+side*axis[i]*door.extra.door.width/2 end
        local m={moving=mesh.moving,solid=mesh.solid,hidden=mesh.hidden,mat=mesh.mat,
                 pivot=pivot,box=bounds()}
        return m
    end
    local parts={}
    for _,mesh in ipairs(meshes) do
        local door=mesh.moving and objects["object_Door_"..mesh.moving]
        local d=door and door.extra.door
        if d and d.hinge then
            assert(d.hinge=="LEFT" or d.hinge=="RIGHT" or d.hinge=="DOUBLE","invalid hinge")
            local a=math.rad(d.angle)
            local axis={-math.sin(a),0,math.cos(a)}
            local leaves={}
            for _,tri in ipairs(mesh) do
                local side=d.hinge=="RIGHT" and 1 or -1
                if d.hinge=="DOUBLE" then
                    local sum=0
                    for _,v in ipairs(tri) do
                        sum=sum+(v[1]-door.pos[1])*axis[1]+(v[3]-door.pos[3])*axis[3]
                    end
                    side=sum>0 and 1 or -1
                end
                local part=leaves[side]
                if not part then
                    part=leaf(mesh,door,axis,side)
                    leaves[side]=part
                    parts[#parts+1]=part
                end
                for _,v in ipairs(tri) do
                    for i=1,3 do v[i]=v[i]-part.pivot[i] end
                    extend(part.box,v)
                end
                part[#part+1]=tri
            end
        else
            parts[#parts+1]=mesh
        end
    end
    if #queue>0 then materials[-1]=white end
    for _,group in ipairs(queue) do
        local mesh={mat=white,moving=group.moving,solid=false}
        local door=group.moving and objects["object_Door_"..group.moving]
        local d=door and door.extra.door
        if d and d.hinge then
            assert(d.hinge=="LEFT" or d.hinge=="RIGHT" or d.hinge=="DOUBLE","invalid hinge")
            local a=math.rad(d.angle)
            local axis={-math.sin(a),0,math.cos(a)}
            for side=-1,1,2 do
                if d.hinge=="DOUBLE" or side==(d.hinge=="RIGHT" and 1 or -1) then
                    local plane=d.hinge=="DOUBLE" and {axis[1],0,axis[3],-side*d.width/2} or nil
                    parts[#parts+1]=emitSurface(group,leaf(mesh,door,axis,side),plane)
                end
            end
        else
            parts[#parts+1]=emitSurface(group,mesh)
        end
    end
    meshes=parts
    assert(objects.start and #meshes>0 and #meshes<2048,"world needs geometry and a start marker")
end
loadModel(...)
progress(55)
-- Release GLB binary data, accessors and vertex caches before decoding
-- textures and loading the shared scene resources.
collectgarbage()

)OBM"
