R"OBM(
-- Trusted scene reader. The only mod inputs are GLB data and the names of
-- its markers. Game objects are imported by name from the installation.
local pack, unpack, concat, zeros = string.pack, string.unpack, table.concat, function(n) return string.rep("\0",n) end
local function word(x) return pack("<I4",x) end
local function at(s,i) return (unpack("<I4",s,i+1)) end
local function align(s) return s..zeros((-#s)%16) end
local function buffer(s)
    local parts,size={s or ""}, #(s or "")
    local function add(bytes)
        local pos=size
        parts[#parts+1]=bytes
        size=size+#bytes
        return pos
    end
    return add,function() return concat(parts) end
end

-- Read the packed serializer's objects without interpreting proprietary
-- controller fields. All string references stay in the local dictionary.
local bank, names, properties = resource("GMS"), resource("BUF"), resource("PRP")
local function readLibrary(bank,names,properties)
    local header={unpack("<"..("I4"):rep(18),bank)}
    local tree, strings, ids = header[1],{},{}
    local start=32+at(properties,27)
    for s in properties:sub(32,start-1):gmatch("([^%z]*)%z") do
        ids[s]=#strings
        strings[#strings+1]=s
    end
    local p=start+4
    local function take(tag)
        assert(properties:byte(p)==tag,"unexpected property tag at "..p)
        local v=at(properties,p)
        p=p+5
        return v
    end
    local widths={0,0,4,4,1,1,1,2,4,4,8,4,[14]=4,[125]=0}
    local function readObject()
        local first,depth=p,0
        repeat
            local t=properties:byte(p)
            p=p+1
            if t==2 or t==1 then
                depth=depth+1
                if t==1 then p=p+4 end
            elseif t==126 or t==124 then depth=depth-1
            elseif t==13 or t==15 then p=p+4+at(properties,p-1)*(t==15 and 4 or 1)
            else p=p+assert(widths[t],"invalid property type") end
        until depth==0
        return properties:sub(first,p-1)
    end
    local defines={}
    for i=1,take(4) do
        local from=p
        local name=strings[take(12)+1]
        local kind=take(9)
        if kind==2 or kind==3 then take(9);readObject()
        elseif kind==17 then for j=1,take(4) do take(12) end
        else take(12) end
        defines[i]={name=name,bytes=properties:sub(from,p-1)}
    end

    local count,lookup,byNumber=0,{},{}
    local function readNode(parent)
        local n={name="ROOT",children={},controls={}}
        if parent then
            local pos=tree+4+count*8
            count=count+1
            local rec=(at(bank,pos)&0xffffff)*4
            n.record=bank:sub(rec+1,rec+56)
            byNumber[at(n.record,48)]=n
            n.type=at(n.record,20)
            n.flags=at(n.record,28)
            n.light=at(bank,pos+4)
            n.name=unpack("z",names,at(n.record,0)+1)
        end
        n.path=parent and (parent.."\\"..n.name) or "ROOT"
        lookup[n.path:lower()]=n
        n.props=readObject()
        for j=1,take(4) do
            local name=strings[take(12)+1]
            n.controls[j]={name,readObject()}
        end
        for j=1,take(4) do n.children[j]=readNode(n.path) end
        return n
    end
    local library=readNode()
    assert(count==at(bank,tree),"inconsistent installed resources")
    return library,lookup,byNumber,strings,ids,header,defines
end
local library,lookup,byNumber,strings,ids,header,defines=readLibrary(bank,names,properties)
local oldStatic={}
local function token(s,kind)
    if not ids[s] then ids[s]=#strings; strings[#strings+1]=s end
    return string.char(kind or 12)..word(ids[s])
end
local function i32(v) return "\9"..word(v) end
local function float(v) return "\10"..pack("<f",v) end
local function container(n) return "\4"..word(n) end
local function array(values)
    local data={}
    for i,v in ipairs(values) do data[i]=float(v) end
    return "\1"..word(#values)..concat(data).."\124"
end
local origin={0,0,0}
local function transform(pos,angle)
    local a=math.rad(angle or 0)
    local c,s=math.cos(a),math.sin(a)
    return array({-s,0,c,0,1,0,c,0,s})..array(pos)
end
local function common(pos,angle,prim,basis)
    local pose=basis and array(basis)..array(pos) or transform(pos,angle)
    return "\2"..token("BOUNDING_Static",14)..pose.."\6\0"..i32(prim or 0)
end

properties=nil

-- ZGeomBuffer assigns siblings in draw-list and category order. Both lighting
-- and collision reference those runtime slots rather than geometry numbers.
local function slot(n)
    local t=n.type
    local k=3
    if t==0x100462 then k=1
    elseif t & 0x100000~=0 then k=0
    elseif t & 0x200000~=0 and t~=0x200012 and t~=0x20001c then k=1
    elseif t & 0x800000~=0 and t~=0x800001a then k=2 end
    return 8*n.record:byte(54)+k+1
end
local function assign(root,old)
    local nextRef,rows=2,{}
    local function group(n)
        local row,first={},{}
        for j=1,24 do row[j]=0 end
        for _,child in ipairs(n.children) do
            local k=slot(child)
            row[k]=row[k]+1
        end
        for j=1,24 do first[j]=nextRef;nextRef=nextRef+row[j] end
        rows[#rows+1]=pack("<"..("I4"):rep(24),table.unpack(row))
        for _,child in ipairs(n.children) do
            local k=slot(child)
            child[old and "source" or "ref"]=first[k]
            first[k]=first[k]+1
            if child.type & 0x100000~=0 then group(child) end
        end
    end
    group(root)
    return word(#rows)..concat(rows)
end
local function containers(n,list)
    if not n.type or n.type==0x100021 or n.type==0x10003f then list[#list+1]=n end
    for i=#n.children,1,-1 do containers(n.children[i],list) end
end
assign(library,true)
containers(library,oldStatic)
local appendName,allNames=buffer(names)
local identity=pack("<fffffffff",0,0,1,0,1,0,1,0,0)
local function node(name,t,flags,props,prim,source)
    local nr=header[16]
    header[16]=nr+1
    local offset=appendName(align(name.."\0"))
    local r=source and source.record or zeros(56)
    r=word(offset)..r:sub(5,12)..word(prim or at(r,12))..r:sub(17,20)..word(t)..r:sub(25,28)..word(flags)..r:sub(33,48)..word(nr)..r:sub(53)
    return {name=name,record=r,type=t,flags=flags,props=props,children={},controls={}}
end
local function insert(parent,n)
    parent.children[#parent.children+1]=n
    return n
end
local function group(name,pos,yaw)
    return node(name,0x100001,0x3000000,common(pos,yaw)..float(1).."\6\1\6\1\126")
end
local function move(n,pos,yaw)
    assert(n.props:byte(7)==1 and n.props:byte(58)==1,"missing object transform: "..n.name)
    n.props=n.props:sub(1,6)..transform(pos,yaw)..n.props:sub(79)
end
-- Retain the model and rig data only. Scene scripts and controllers must
-- never be inherited from the character or outfit used for appearance.
local function modelNode(n,name,extraFlags)
    assert(n,"unknown object resource")
    return node(name,n.type,n.flags | (extraFlags or 0),n.props,nil,n)
end
local function serialize(root,nav)
    local counters=assign(root,false)
    local add,body=buffer(bank)
    local function append(s) return add(align(s)) end
    local mat=append(identity)
    local pos=append(zeros(12))
    local entries,remap,used,types={},{[1]=1},{},{}
    local function visit(n,path,depth)
        used[path:lower()]=true
        if n.record then
            entries[#entries+1]={n=n,depth=depth}
            if n.source then remap[n.source]=n.ref end
            types[n.type]=(types[n.type] or 0)+1
        end
        for _,c in ipairs(n.children) do visit(c,path.."\\"..c.name,depth+1) end
    end
    visit(root,"ROOT",0)
    local prp,objectCount={container(#defines)},0
    for i,d in ipairs(defines) do prp[#prp+1]=d.bytes end
    local function writeNode(n)
        objectCount=objectCount+1+#n.controls
        prp[#prp+1]=n.props..container(#n.controls)
        for _,c in ipairs(n.controls) do prp[#prp+1]=token(c[1])..c[2] end
        prp[#prp+1]=container(#n.children)
        for _,child in ipairs(n.children) do writeNode(child) end
    end
    writeNode(root)
    for i,s in ipairs(strings) do
        local path=s:lower()
        if path:sub(1,5)=="root\\" and not used[path] then strings[i]="" end
    end
    local dict=concat(strings,"\0").."\0"
    supply("PRP","IOPacked v0.1\0\0"..pack("<I4I4I4I4",13,0,#strings-1,#dict)..dict..word(objectCount)..concat(prp).."\6\0\127")
    -- Each receiver and emitter gets a private list, even with no static
    -- neighbours. An ID of zero would address the table header.
    local lightBase=header[7]+4
    local lightWords,lists=4,{}
    local function light(n)
        if (n.light or 0)==0 and n.flags & 0x8080==0 then return 0 end
        local out={}
        if (n.light or 0)~=0 then
            local k=lightBase+4*n.light
            repeat
                k=k+4
                local v=at(bank,k)
                local a=(v+96)//112+1
                local b=a
                if v&2~=0 then k=k+4; v=at(bank,k); b=(v+96)//112+1 end
                for i=a,b do
                    local r=remap[i]
                    if r and r>1 then out[#out+1]=(r-1)*112-96 end
                end
            until v&1~=0
        end
        if #out==0 then out[1]=0 end
        out[#out]=out[#out]|1
        local id=lightWords
        lists[#lists+1]=word(0)..pack("<"..("I4"):rep(#out),table.unpack(out))
        lightWords=lightWords+1+#out
        return id
    end
    local words,depth={},1
    for i,e in ipairs(entries) do
        local n=e.n
        local rec=n.record
        if not n.source then rec=rec:sub(1,4)..word(mat)..word(pos)..rec:sub(13) end
        local off=append(rec)
        local opens=#n.children>0 and 1 or 0
        words[i]=pack("<I4I4",(off//4)|(opens<<24)|((depth-e.depth)<<25),light(n))
        depth=e.depth+opens
    end
    local dynamic,runtime=at(bank,lightBase+4),at(bank,lightBase+8)
    header[7]=append(pack("<I4I4I4I4I4",(lightWords+dynamic+runtime)*4,lightWords,dynamic,runtime,0xffffffff)..concat(lists)..zeros((dynamic+runtime)*4))
    header[1]=append(word(#words)..concat(words))
    header[6]=append(counters)
    header[11]=append(word(0))
    header[14]=append(word(#nav)..nav)
    header[17]=0
    local old=header[5]
    for i=0,at(bank,old)-1 do
        local k=old+4+12*i
        local t=at(bank,k)
        types[t]=math.max(types[t] or 0,at(bank,k+4))
    end
    local order,rows={},{}
    for t in pairs(types) do order[#order+1]=t end
    table.sort(order)
    for i,t in ipairs(order) do rows[i]=pack("<I4I4I4",t,types[t],0) end
    header[5]=append(word(#rows)..concat(rows))
    local gms=pack("<"..("I4"):rep(18),table.unpack(header,1,18))..body():sub(73)
    supply("GMS",pack("<I4I4B",#gms,#gms+9,1)..gms)
    supply("BUF",allNames())
    return remap
end
)OBM"
