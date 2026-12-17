"""Read-only comparison against Steam v2.02.0. Does not authorize installation.
Resolve LFMO entries by stored name before comparing IDs in their own 03 table."""
from pathlib import Path
import collections,json,struct,sys
assert __debug__ and sys.flags.isolated and sys.flags.dont_write_bytecode
here=Path(__file__).resolve().parent
n=here.parent
p=n.parent
sys.path.insert(0,str(p/'staff'))
from archives import ROOT,read,order,checksum,u32,u16,sha,lfio
ref=p/'live_20261215_2119/backup-D12/archive'
stock=ROOT/'dist/Nioh3_ModSuite_v1.0.0-rc2/payload/profiles/Standalone_FullSkates'
v7=n/'join07/rev04/payload/archive'
v8=here/'rev02/payload/archive'
assert checksum(ref/'lfm_order_03.bin')=='d7e60a8e3b157f142df16dd122739a12229bb275ee38b90f66732c5207ee21cf'
assert checksum(v8/'lfm_order_03.bin')=='f423e46f82ffeaae76c1e1404b16633181b8fef43463de3d3cdc5847c3bbed73'
assert checksum(stock.parents[1]/'release_manifest.json')=='8312c0cd1907105ae480657dccddcdcfb8476b3c0f2958e22391045c5b894c81'
manifest=json.loads((stock.parents[1]/'release_manifest.json').read_bytes())
pins={row['name']:row['sha256'].lower() for row in manifest['vanilla_baseline']['archives'] if row['name'].endswith('_03.bin')}
assert len(pins)==2 and all(checksum(stock/k)==val for k,val in pins.items())
standard=read(3,stock)
names=order(3,ref)
tree=order(3,v8)
assert len(names)==standard.entry_count==1295 and tree==names|{1295:tree[1295]}
staff={0xf17a,*range(0xf190,0xf1a0),*range(0xf1b0,0xf1b6)}
katana={0xf181,0xf182}
# Width, ID offset, reader and added primary keys. Do not look for IDs in arbitrary bytes.
layout={
109:(36,8,u32,{0xf17f}),182:(432,0,u32,set()),235:(416,0x152,u16,{0xf177,0xf17c}),
294:(192,24,u16,katana|staff),469:(28,0,u32,{0xf174}),474:(36,8,u32,{0xf17e}),
917:(148,0,u32,katana|staff),970:(920,0x64,u32,set()),992:(128,24,u32,{0xf174}),
1003:(24,4,u32,katana),1042:(96,8,u32,{0xf1b6}),1085:(20,12,u16,{0xf1a1,0xf1a2,0xf1a3}),
1130:(108,0,u32,{0xf17d})}
def ensure(x,note):
    if not x:raise ValueError(note)
def records(k,r):
    width,offset,read_key,_=layout[k]
    ensure(len(r)>=8 and r[:4]==bytes.fromhex('00220420'),f'03[{k}] unknown header')
    count=u32(r,4)
    end=8+width*count
    ensure(0<count<=100000 and end<=len(r),f'03[{k}] count or record shape')
    if k in (970,992,1003):
        ensure(end<len(r) and r[-1:]==bytes(1),f'03[{k}] string block')
    else:ensure(end==len(r),f'03[{k}] stride')
    out=[]
    for j in range(count):
        row=r[8+j*width:8+(j+1)*width]
        if k in (970,992,1003):
            off=end+u32(row,0)
            ensure(off<len(r) and b'\0' in r[off:],f'03[{k}] name offset')
        out.append((read_key(row,offset),row))
    if k!=469:ensure(len({key for key,row in out})==len(out),f'03[{k}] duplicate key')
    return out
old={k:records(k,standard.decompress_entry(k)) for k in layout}
def by_key(table):
    data=collections.defaultdict(list)
    for i,(key,row) in enumerate(table):data[key].append((i,row))
    return data
def examine(paths,count,get):
    ensure(len(paths)==count and set(paths)==set(range(count)) and len(set(paths.values()))==count,'LFMO entries do not match')
    index={path:i for i,path in paths.items()}
    report=dict(recognized_as_compatible=False,entry_count=count,extra_tree_path_present=tree[1295] in index,
                same_game_layout=count==len(names) and paths==names,reserved={},tables={},blocked=[])
    for k in layout:
        try:
            ensure(names[k] in index,f'03[{k}] no previous LFMO name')
            at=index[names[k]]
            r=get(at)
            now=records(k,r)
            previous,current=by_key(old[k]),by_key(now)
            old_ids=previous.keys()
            ids=current.keys()
            occupied=sorted(layout[k][3]&ids)
            moved=[key for key in old_ids&ids if [x[0] for x in previous[key]]!=[x[0] for x in current[key]]]
            changed=[key for key in old_ids&ids if [x[1] for x in previous[key]]!=[x[1] for x in current[key]]]
            report['tables'][str(k)]=dict(member=at,rows=len(now),prior=len(old[k]),sha256=sha(r),added=len(ids-old_ids),
                removed=len(old_ids-ids),moved=len(moved),modified=len(changed),occupied=[f'{i:04X}' for i in occupied])
            if occupied:report['blocked'].append(f'03[{k}] {len(occupied)} mod keys already in use')
            for label,check in {
                294:[('skill_owner_16',lambda t:t[0xac]==16)],
                474:[('tree_owner_16',lambda t:u32(t,32)==16),('tree_link_4CF4',lambda t:0x4cf4 in struct.unpack_from('<5I',t,12))],
                992:[('category_order_16',lambda t:u32(t,20)==16)],
                469:[('form_01EB',lambda t:u16(t,24)==0x1eb),('bank_3F434E90',lambda t:u32(t,20)==0x3f434e90)],
                182:[('loot_slot_occupied',lambda t:u32(t,0) in (0x5a236,0x81230,0x6174) and any(t[224:240]))],
                1085:[('blend_key',lambda t:u32(t,0) in (0xffffe101,0xffffe102,0xffffe103))]
            }.get(k,[]):
                found=[i for i,(_,row) in enumerate(now) if check(row)]
                report['reserved'][label]=found
                if found:report['blocked'].append(label)
            if k==182:
                ensure({0x5a236,0x81230,0x6174}<=ids,'03[182] original drop groups unavailable')
        except (ValueError,struct.error) as error:report['blocked'].append(str(error))
    if report['extra_tree_path_present']:report['blocked'].append('additional LFMO name in use')
    return report
def check(folder):
    folder=folder.resolve()
    a=read(3,folder)
    known=all(checksum(folder/k)==v for k,v in pins.items())
    # The frozen RC2 zip carries no order file. Only its exact stock pair can use the archived original map.
    # The base helper checks the historical D12 LFMO at its default live path. Here we are inspecting the supplied version.
    paths=names if folder==stock and known else lfio.parse_lfmo(folder/'lfm_order_03.bin')
    result=examine(paths,a.entry_count,a.decompress_entry)
    result['stock_v202_pair']=known
    result['hashes']={k:checksum(folder/k) for k in pins}
    if not known:result['blocked'].append('v2.02.0 stock archive pair differs, rebuild against the new baseline')
    if paths!=names:result['blocked'].append('order, table indices or entry count changed')
    return result
def test():
    clean=check(stock)
    assert clean['stock_v202_pair'] and not clean['blocked'],clean['blocked']
    d=check(ref)
    assert set(d['tables']['294']['occupied'])=={'F181','F182'}
    a,b=check(v7),check(v8)
    assert a['tables']['1042']['occupied']==[] and b['tables']['1042']['occupied']==['F1B6']
    for k,spec in layout.items():assert set(b['tables'][str(k)]['occupied'])=={f'{v:04X}' for v in spec[3]},k
    assert all(b['reserved'].values()) and b['extra_tree_path_present']
    assert len(b['reserved']['skill_owner_16'])==23 and len(b['reserved']['loot_slot_occupied'])==3
    # A moved member and genuine same-table collision must be located by name, not old ordinal.
    changed=dict(names)
    changed[294],changed[758]=names[758],names[294]
    src=standard.decompress_entry(294)
    new=src[:4]+struct.pack('<I',u32(src,4)+1)+src[8:]+src[8:200]
    one=bytearray(new)
    struct.pack_into('<H',one,len(new)-192+24,0xf190)
    def table(i):
        if i==758:return bytes(one)
        if i==294:return standard.decompress_entry(758)
        return standard.decompress_entry(i)
    order_changed=examine(changed,1295,table)
    assert order_changed['tables']['294']['member']==758 and order_changed['tables']['294']['occupied']==['F190']
    assert not order_changed['tables']['235']['occupied'] # 758 contains unrelated F177.
    malformed=examine(names,1295,lambda i:standard.decompress_entry(i)[:-1] if i==235 else standard.decompress_entry(i))
    assert '235' not in malformed['tables'] and any('235' in msg for msg in malformed['blocked'])
    missing=examine(names|{1042:'unrelated'},1295,standard.decompress_entry)
    assert '1042' not in missing['tables'] and any('1042' in msg for msg in missing['blocked'])
    print('PASS 13 table keys and 8 reserved locations, stock, D12, split07, split08')
    print('PASS shifted table, genuine SID collision, irrelevant F177 ignored, truncated and missing tables rejected')
    print('Only a 03 comparison. A new game, mod, or save is never approved by this check.')
if __name__=='__main__':
    assert len(sys.argv)==2
    if sys.argv[1]=='--test':test()
    else:
        data=check(Path(sys.argv[1]))
        print(json.dumps(data,ensure_ascii=False,indent=2))
        if data['blocked']:sys.exit(2)
