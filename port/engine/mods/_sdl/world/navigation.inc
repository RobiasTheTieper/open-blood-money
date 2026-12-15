R"OBM(
-- Build Pathfinder4 from ordinary, editable GLB triangles at load time.
-- Each graph has a single-valued XZ lookup. Flood across shared 3D edges
-- until the surface folds over itself, then join graphs at paired exits.
local function surfaces()
    local edges,groups={},{}
    local function key(v)
        return ("%.2f/%.2f/%.2f"):format(v[1]+1e-5,v[2]+1e-5,v[3]+1e-5)
    end
    for _,t in ipairs(walk) do
        local a,b,c=table.unpack(t)
        local d=(b[1]-a[1])*(c[3]-a[3])-(b[3]-a[3])*(c[1]-a[1])
        assert(math.abs(d)>.001,"vertical or degenerate nav triangle")
        local x=((b[2]-a[2])*(c[3]-a[3])-(c[2]-a[2])*(b[3]-a[3]))/d
        local z=((b[1]-a[1])*(c[2]-a[2])-(c[1]-a[1])*(b[2]-a[2]))/d
        t.plane=pack("<fff",x,z,a[2]-x*a[1]-z*a[3])
        if d>0 then t[2],t[3]=c,b end
        t.edges,t.box={},bounds()
        for k=1,3 do
            local v,w=t[k],t[k%3+1]
            extend(t.box,v)
            local p,q=key(v),key(w)
            assert(p~=q and not edges[p..":"..q],"duplicate navigation edge")
            local dx,dz=w[3]-v[3],v[1]-w[1]
            local len=math.sqrt(dx*dx+dz*dz)
            local e={t=t,k=k,x=dx/len,z=dz/len,offset=(dx*v[1]+dz*v[3])/len}
            local other=edges[q..":"..p]
            if other then e.other,other.other=other,e end
            t.edges[k],edges[p..":"..q]=e,e
        end
    end
    local function separated(a,b)
        for _,e in ipairs(a.edges) do
            local outside=true
            for _,p in ipairs(b) do
                if e.x*p[1]+e.z*p[3]>e.offset+.001 then outside=false;break end
            end
            if outside then return true end
        end
    end
    -- A sparse grid bounds the overlap work on large generated floors.
    local function bins(t,g,insert)
        local b=t.box
        local x0,x1=math.floor(b[1]/500),math.floor(b[4]/500)
        local z0,z1=math.floor(b[3]/500),math.floor(b[6]/500)
        if (x1-x0+1)*(z1-z0+1)>256 then
            if insert then g.large[#g.large+1]=t end
            return g
        end
        local result={}
        for x=x0,x1 do for z=z0,z1 do
            local key=x*8192+z
            local cell=g.cells[key]
            if insert then
                if not cell then cell={};g.cells[key]=cell end
                cell[#cell+1]=t
            elseif cell then
                for _,q in ipairs(cell) do result[#result+1]=q end
            end
        end end
        for _,q in ipairs(g.large) do result[#result+1]=q end
        return result
    end
    local function fits(t,g)
        local b=t.box
        if #g==0 then return true end
        -- Cut on the ramp instead of across the entire landing. This also
        -- keeps the per-node exit distance table within its 16-bit range.
        if b[2]>g.box[2]+180 then return false end
        -- Only test triangles with intersecting projections and different
        -- elevations. Adjacent faces may share a boundary.
        for _,q in ipairs(bins(t,g,false)) do
            local a=q.box
            if a[4]>b[1] and a[1]<b[4] and a[6]>b[3] and a[3]<b[6]
                and not separated(t,q) and not separated(q,t) then
                assert(math.max(a[5]-b[2],b[5]-a[2])>=120,"overlapping navigation at similar heights")
                return false
            end
        end
        return true
    end
    table.sort(walk,function(a,b) return a.box[2]<b.box[2] end)
    for _,start in ipairs(walk) do
        if not start.group then
            local g={id=#groups,cells={},large={},box=bounds(),exits={},nodes={}}
            groups[#groups+1]=g
            local queue={start}
            start.seen=g
            for _,t in ipairs(queue) do
                if fits(t,g) then
                    bins(t,g,true)
                    g[#g+1],t.group=t,g
                    for _,v in ipairs(t) do extend(g.box,v) end
                    for _,e in ipairs(t.edges) do
                        local n=e.other and e.other.t
                        if n and not n.group and n.seen~=g then
                            n.seen=g
                            queue[#queue+1]=n
                        end
                    end
                end
            end
        end
    end
    return groups
end

-- Exit routes store a global subnode (the next divider), not a node ID.
local function routes(g,out)
    local count=#g.exits
    assert(count<=100 and #out+2*#g.nodes*count<=65535,"too many floor connections, simplify navigation")
    for exit=1,count do
        local root=g.nodes[exit]
        local dist,parent,active,queue={[root]=0},{},{[root]=true},{root}
        for _,u in ipairs(queue) do
            active[u]=nil
            for _,edge in ipairs(u.paths) do
                local v=edge.to
                local d=dist[u]+edge.cost
                if not dist[v] or d<dist[v] then
                    dist[v],parent[v]=d,edge.divider
                    if not active[v] then queue[#queue+1],active[v]=v,true end
                end
            end
        end
        for i,n in ipairs(g.nodes) do
            local j=g.firstDist+2*((i-1)*count+exit-1)
            out[j+1]=pack("<i2",math.min(32767,math.floor(dist[n]+.5)))
            out[j+2]=pack("<i2",parent[n] or -1)
        end
    end
end

local function navigation(keys)
    local y=objects.start.pos[2]
    if #walk==0 then
        local a,b,c,d={limits[1],y,limits[3]},{limits[1],y,limits[6]},{limits[4],y,limits[6]},{limits[4],y,limits[3]}
        walk={{a,b,c},{a,c,d}}
    end
    assert(#walk<=10000,"navigation mesh too large")
    local groups=surfaces()
    local nodes,verts,sub,corner,split,comps,graphs={},{},{},{},{},{},{}
    local heights,planes,links,dist={},{},{},{}
    local ci=0
    for _,g in ipairs(groups) do
        for _,t in ipairs(g) do
            t.id,ci=ci,ci+1
            for k,e in ipairs(t.edges) do
                if e.other and not e.node then
                    local v,w=t[k],t[k%3+1]
                    local n={x=(v[1]+w[1])/2,z=(v[3]+w[3])/2,h=(v[2]+w[2])/2,t=t,paths={}}
                    e.node=n
                    if e.other.t.group==g then
                        e.other.node=n
                    else
                        n.exit,n.localId=e.other,#g.exits
                        g.exits[#g.exits+1]=n
                    end
                end
            end
        end
    end
    for _,g in ipairs(groups) do
        local firstNode,firstComp,firstSplit,firstVert=#nodes,#comps,#split,#verts
        local function add(n)
            n.id=#nodes
            g.nodes[#g.nodes+1]=n
            local l,r=0,0
            if n.exit then
                local peer=n.exit.node
                l,r=#links,#links+1
                links[r]=pack("<i2i2i2BBI2I2I4",0,peer.localId,peer.t.group.id,1,0,65535,0,0)
            end
            nodes[#nodes+1]=pack("<fffi2i2i2i2",n.x,n.z,n.h,l,r,n.t.id,g.id)
        end
        for _,n in ipairs(g.exits) do add(n) end
        for i,t in ipairs(g) do
            local first=#sub
            local fail=i<#g and #split+3 or -1
            for k,e in ipairs(t.edges) do
                local v,n=t[k],e.node
                local target=n and not n.exit and e.other.t.id or -1
                split[#split+1]=pack("<i2i2fff",fail,k<3 and #split+1 or -2-t.id,e.x,e.z,e.offset-.01)
                -- Movement traces read the corner neighbour independently
                -- of A*'s paired exit nodes. A -1 here creates an invisible wall.
                corner[#corner+1]=pack("<i2i2",e.other and e.other.t.id or -1,#verts)
                local prev=t.edges[(k+1)%3+1]
                local x,z=prev.x+e.x,prev.z+e.z
                local len=math.sqrt(x*x+z*z)
                verts[#verts+1]=pack("<fffff",v[1],v[3],v[2],x/len,z/len)
                if n then
                    if not n.id then add(n) end
                    e.divider=#sub
                    sub[#sub+1]=pack("<i2i2i2i2",n.id,n.exit and -1 or k-1,t.id,target)
                end
            end
            if #g.exits>0 then
                for _,a in ipairs(t.edges) do for _,b in ipairs(t.edges) do
                    local u,v=a.node,b.node
                    if u and v and u~=v then
                        local cost=math.sqrt((u.x-v.x)^2+(u.z-v.z)^2+(u.h-v.h)^2)
                        u.paths[#u.paths+1]={to=v,cost=cost,divider=a.divider}
                    end
                end end
            end
            heights[#heights+1]=pack("<i2i2fff",-1-t.id,-1-t.id,0,0,0)
            planes[#planes+1]=t.plane
            comps[#comps+1]=pack("<BBBBI4i2i2i2i2i2I2",3,#sub-first,0,0,0,g.id,#corner-3,first,-1,t.id,0xcdcd)
        end
        local b=g.box
        g.firstDist=#dist
        routes(g,dist)
        graphs[#graphs+1]=pack("<"..("i2"):rep(8).."I2i2i2i2ffffff",#g.nodes,#verts-firstVert,#g,#g.exits,0,
            firstNode,firstVert,firstComp,g.firstDist,firstSplit,firstComp,#walk,b[1],b[2]-100,b[3],b[4],b[5]+100,b[6])
    end
    -- A doorway can cut across any walk triangle. Keep its centre and
    -- jamb outside the search graph and attach the action to the final
    -- path only if it crosses that span. Graph zero starts at node zero.
    for _,key in ipairs(keys) do
        local o=objects[key]
        if o.controller then
            assert(#nodes+2<=16384 and #links<16384,"too many navigation references for doors")
            local x,y,z=table.unpack(o.pos)
            local d=o.extra.door
            local a,r=math.rad(d.angle),d.width/2
            local id=#nodes
            nodes[id+1]=pack("<fffi2i2i2i2",x,z,y,0,0,0,0)
            nodes[id+2]=pack("<fffi2i2i2i2",x-math.sin(a)*r,z+math.cos(a)*r,y,0,0,0,0)
            -- eDoorSpan, PWA_DOOR and the packed controller geometry number.
            links[#links+1]=pack("<i2i2i2BBI2I2I4",0,id,0,0x82,7,65535,0,at(o.controller.record,48))
        end
    end
    local header,body={},{}
    for _,a in ipairs({split,heights,planes,comps,graphs,nodes,verts,links,dist,corner,sub,{},{},{}}) do
        header[#header+1],body[#body+1]=pack("<I2",#a),concat(a)
    end
    return concat(header)..concat(body)
end
)OBM"
